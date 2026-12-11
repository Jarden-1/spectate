#include "mobile_card_capture.h"
#include "mobile_card_recognizer.h"
#include "mobile_capture_image.h"

#include <QDateTime>
#include <QFile>
#include <QJniEnvironment>
#include <QJniObject>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <utility>

namespace {
const auto previewIndex = QStringLiteral(":/spectate/card-index/card-index.json");

double milliseconds(ratcast::Timestamp stamp) {
    return double(std::chrono::duration_cast<std::chrono::milliseconds>(stamp.time_since_epoch()).count());
}

bool inPicture(const QRectF& rect) {
    return std::isfinite(rect.x()) && std::isfinite(rect.y()) &&
           std::isfinite(rect.width()) && std::isfinite(rect.height()) &&
           rect.x() >= 0 && rect.y() >= 0 && rect.right() <= 1.001 && rect.bottom() <= 1.001 &&
           rect.width() > 0 && rect.height() > 0;
}

QImage cropFrom(const QImage& image, const QRectF& region) {
    const QRectF pixels(region.x() * image.width(), region.y() * image.height(),
                        region.width() * image.width(), region.height() * image.height());
    const auto bounds = pixels.toAlignedRect().intersected(image.rect());
    if (bounds.width() < 18 || bounds.height() < 18) return {};
    return image.copy(bounds).convertToFormat(QImage::Format_RGBA8888);
}

QImage thumbnail(const QImage& image) {
    return image.scaled(20, 20, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                .convertToFormat(QImage::Format_Grayscale8);
}

bool stillShowing(const QImage& a, const QImage& b) {
    if (a.isNull() || b.size() != a.size()) return false;
    unsigned change = 0;
    for (int y = 0; y < a.height(); ++y) {
        const auto* before = a.constScanLine(y);
        const auto* after = b.constScanLine(y);
        for (int x = 0; x < a.width(); ++x)
            change += unsigned(std::abs(int(before[x]) - int(after[x])));
    }
    return change <= unsigned(a.width() * a.height() * 11);
}
}  // namespace

class MobileCardCapture::Frames {
public:
    class Tap final : public ratcast::VideoSource {
    public:
        Tap(std::unique_ptr<ratcast::VideoSource> source, std::shared_ptr<Frames> frames)
            : source_(std::move(source)), frames_(std::move(frames)), owner_(++frames_->nextOwner_) {}
        ~Tap() override { stop(); }

        ratcast::Result<void> start(Sink sink, EndHandler ended) override {
            if (started_ || frames_->stopping()) return ratcast::fail(ratcast::Errc::Unavailable);
            frames_->replace(owner_, std::move(sink), std::move(ended));
            const auto started = source_->start(
                [frames = frames_, owner = owner_](ratcast::VideoFrame frame) {
                    frames->record(owner, std::move(frame));
                }, [frames = frames_, owner = owner_](ratcast::Result<void> result) {
                    frames->ended(owner, std::move(result));
                });
            started_ = bool(started);
            if (!started) frames_->finished(owner_);
            return started;
        }
        void stop() override {
            if (!std::exchange(started_, false)) return;
            frames_->finished(owner_);
            frames_->retire(source_);
        }
        void limit_size(uint32_t lines) override { source_->limit_size(lines); }
        void limit_frame_rate(uint32_t rate) override { source_->limit_frame_rate(rate); }

    private:
        const std::shared_ptr<ratcast::VideoSource> source_;
        const std::shared_ptr<Frames> frames_;
        const quint64 owner_;
        bool started_ = false;
    };

    ratcast::VideoFrame latest() {
        std::lock_guard lock(mutex_);
        return last_;
    }

    bool stopping() const { return *pendingStops_ != 0; }

    void setHostUiVisible(bool visible) {
        ratcast::VideoFrame old;
        std::lock_guard lock(mutex_);
        hostUiVisible_ = visible;
        if (visible) std::swap(old, last_);
    }

    double verifiedFrame(bool refresh) {
        using namespace std::chrono_literals;
        std::lock_guard lock(mutex_);
        if (!sink_ || hostUiVisible_ || last_.empty()) return 0;
        const auto now = ratcast::SteadyClock::instance().now();
        if (refresh && now - publishedAt_ > 700ms) {
            auto picture = last_;
            picture.set_capture_time(now);
            sink_(std::move(picture));
            publishedAt_ = now;
        }
        return milliseconds(publishedAt_);
    }

private:
    void replace(quint64 owner, ratcast::VideoSource::Sink sink, ratcast::VideoSource::EndHandler ended) {
        ratcast::VideoFrame old;
        std::lock_guard lock(mutex_);
        owner_ = owner;
        sink_ = std::move(sink);
        ended_ = std::move(ended);
        publishedAt_ = {};
        std::swap(last_, old);
    }
    void record(quint64 owner, ratcast::VideoFrame frame) {
        std::lock_guard lock(mutex_);
        if (hostUiVisible_ || owner_ != owner || !sink_ || frame.capture_time() <= publishedAt_) return;
        std::swap(last_, frame);
        publishedAt_ = last_.capture_time();
        sink_(last_);
    }
    void ended(quint64 owner, ratcast::Result<void> result) {
        std::lock_guard lock(mutex_);
        if (owner_ == owner && ended_) ended_(std::move(result));
    }
    void finished(quint64 owner) {
        ratcast::VideoFrame old;
        std::lock_guard lock(mutex_);
        if (owner_ != owner) return;
        owner_ = 0;
        sink_ = {};
        ended_ = {};
        std::swap(old, last_);
    }
    void retire(std::shared_ptr<ratcast::VideoSource> source) {
        // The source callbacks hold a reference to Frames until stop returns.
        // The application retains Frames longer than any capture.
        ++*pendingStops_;
        QThreadPool::globalInstance()->start([source = std::move(source), pending = pendingStops_]() mutable {
            source->stop();
            source.reset();
            --*pending;
        });
    }

    std::mutex mutex_;
    std::atomic<quint64> nextOwner_ = 0;
    quint64 owner_ = 0;
    bool hostUiVisible_ = true;
    ratcast::VideoFrame last_;
    ratcast::Timestamp publishedAt_;
    ratcast::VideoSource::Sink sink_;
    ratcast::VideoSource::EndHandler ended_;
    std::shared_ptr<std::atomic_int> pendingStops_ = std::make_shared<std::atomic_int>(0);
};

MobileCardCapture::MobileCardCapture(QObject* parent) : QObject(parent), frames_(std::make_shared<Frames>()) {
    worker_.setMaxThreadCount(1);
    automaticWorker_.setMaxThreadCount(1);
    automaticWorker_.setThreadPriority(QThread::LowPriority);
    automaticTimer_.setInterval(220);
    connect(&automaticTimer_, &QTimer::timeout, this, &MobileCardCapture::scanAutomatically);
    validation_.setInterval(1100);
    connect(&validation_, &QTimer::timeout, this, &MobileCardCapture::check);
    deadline_.setSingleShot(true);
    connect(&deadline_, &QTimer::timeout, this, [this] {
        ++request_;
        busy_ = false;
        draft_ = {};
        Q_EMIT status(tr("识别超时，请重新框选说明。"));
    });
}

MobileCardCapture::~MobileCardCapture() {
    automaticWorker_.waitForDone();
    worker_.waitForDone();
}

std::function<MobileCardCapture::Source(MobileCardCapture::Source)> MobileCardCapture::sourceTap() const {
    return [frames = frames_](Source source) {
        return std::make_unique<Frames::Tap>(std::move(source), frames);
    };
}

void MobileCardCapture::setHostUiVisible(bool visible) {
    hostUiVisible_ = visible;
    if (visible) clear();
    frames_->setHostUiVisible(visible);
    if (sharing_) setSharing(true);
}

void MobileCardCapture::setSharing(bool sharing) {
    sharing_ = sharing;
    if (!sharing) clear();
    if (sharing && !hostUiVisible_ && QFile::exists(previewIndex)) {
        if (!automaticTimer_.isActive()) automaticTimer_.start();
    } else {
        automaticTimer_.stop();
    }
}

void MobileCardCapture::scanAutomatically() {
    if (automaticPending_ || busy_ || !entries_.empty()) return;
    const auto frame = frames_->latest();
    if (frame.empty()) return;
    if (frame.capture_time() == lastScan_) {
        if (automaticDirty_)
            publishAutomatic(automaticFrame_);
        else if (!automaticCards_.isEmpty() && lastAutomaticPost_.elapsed() >= 1050)
            publishAutomatic(frames_->verifiedFrame(true));
        return;
    }
    lastScan_ = frame.capture_time();
    automaticPending_ = true;
    automaticWorker_.start([this, frame, generation = automaticGeneration_] {
        QElapsedTimer duration;
        duration.start();
        if (!recognizer_) recognizer_ = std::make_unique<MobileCardRecognizer>(previewIndex);
        auto cards = recognizer_->available() ? recognizer_->read(mobileCaptureImage(frame, 960)) : QVariantList{};
        const auto frameTime = milliseconds(frame.capture_time());
        const auto elapsed = duration.elapsed();
        QMetaObject::invokeMethod(this, [this, generation, frameTime, cards = std::move(cards), elapsed]() mutable {
            automaticFinished(generation, frameTime, std::move(cards), elapsed);
        }, Qt::QueuedConnection);
    });
}

void MobileCardCapture::automaticFinished(qint64 generation, double frame, QVariantList cards, qint64 elapsed) {
    automaticPending_ = false;
    if (generation != automaticGeneration_ || !sharing_ || hostUiVisible_ || busy_ || !entries_.empty()) return;
    if (elapsed > 700 && milliseconds(frames_->latest().capture_time()) > frame + 300) return;
    automaticScanMs_ = elapsed;
    if (cards != automaticCards_) automaticDirty_ = true;
    automaticCards_ = std::move(cards);
    automaticFrame_ = frame;
    if (!automaticDirty_ && lastAutomaticPost_.isValid() && lastAutomaticPost_.elapsed() < 1050) return;
    publishAutomatic(frame);
}

void MobileCardCapture::publishAutomatic(double frame) {
    if (frame <= 0) return;
    if (automaticCards_.isEmpty() && !automaticPublished_) {
        automaticDirty_ = false;
        return;
    }
    if (lastAutomaticPost_.isValid() && lastAutomaticPost_.elapsed() < 200) return;
    automaticPublished_ = !automaticCards_.isEmpty();
    automaticDirty_ = false;
    lastAutomaticPost_.start();
    Q_EMIT cardsUpdated(automaticCards_, frame);
}

QString MobileCardCapture::automaticReport() const {
    if (automaticScanMs_ < 0) return {};
    return tr("自动查卡　最近 %1 毫秒").arg(automaticScanMs_);
}

bool MobileCardCapture::captureStopping() const { return frames_->stopping(); }

void MobileCardCapture::request(int kind, const QRectF& anchor, const QRectF& crop) {
    if (busy_) {
        Q_EMIT status(tr("正在识别上一条说明。"));
        return;
    }
    if (kind < 1 || kind > 3 || !inPicture(anchor) || !inPicture(crop)) return;
    const auto frame = frames_->latest();
    if (frame.empty()) {
        Q_EMIT status(tr("还没收到共享画面，请稍后重试。"));
        return;
    }
    ++request_;
    busy_ = true;
    draft_ = {};
    draft_.target = anchor;
    kind_ = kind;
    deadline_.start(10000);
    worker_.start([this, frame, crop, anchor, request = request_] {
        const QImage picture = mobileCaptureImage(frame);
        const QImage image = cropFrom(picture, crop);
        QJniEnvironment env;
        const auto array = image.isNull() ? QJniObject{}
            : QJniObject::fromLocalRef(env->NewByteArray(jsize(image.sizeInBytes())));
        const QRectF overlap = anchor.intersected(crop);
        // An obscured target cannot be kept by its appearance after the original tooltip closes.
        const bool covered = overlap.width() * overlap.height() > anchor.width() * anchor.height() * .15;
        const QRectF rect = covered ? crop : anchor;
        const QImage targetPixels = array.isValid() ? cropFrom(picture, rect) : QImage{};
        const auto sample = targetPixels.isNull() ? QImage{} : thumbnail(targetPixels);
        QMetaObject::invokeMethod(this, [this, request, rect, sample, size = picture.size()] {
            cropFinished(request, rect, sample, size);
        }, Qt::QueuedConnection);
        if (sample.isNull() || !array.isValid()) return;
        env->SetByteArrayRegion(array.object<jbyteArray>(), 0, jsize(image.sizeInBytes()),
                                reinterpret_cast<const jbyte*>(image.constBits()));
        QJniObject::callStaticMethod<void>("spectate/mobile/ScreenCardReader", "recognize", "(J[BII)V",
            jlong(request), array.object(), jint(image.width()), jint(image.height()));
    });
}

void MobileCardCapture::cropFinished(qint64 request, QRectF rect, QImage sample, QSize pictureSize) {
    if (request != request_) return;
    if (sample.isNull()) {
        busy_ = false;
        deadline_.stop();
        Q_EMIT status(tr("没能读取目标和说明，请放大框选范围后重试。"));
        return;
    }
    draft_.referenceRect = rect;
    draft_.reference = std::move(sample);
    draft_.pictureSize = pictureSize;
}

void MobileCardCapture::recognized(qint64 request, const QString& name, const QString& details, int health) {
    if (request != request_ || !busy_) return;
    busy_ = false;
    deadline_.stop();
    if (name.isEmpty() || (kind_ != 2 && details.trimmed().isEmpty())) {
        Q_EMIT status(name.isEmpty() ? tr("没认出名称，请把标题和说明一起框进去。")
                                    : tr("已认出名称，请把效果正文也框进去。"));
        return;
    }
    const QString kind = kind_ == 2 ? QStringLiteral("monster")
        : kind_ == 3 ? QStringLiteral("skill") : QStringLiteral("item");
    const auto& anchor = draft_.target;
    draft_.card = {{QStringLiteral("id"), QStringLiteral("android-detail-%1").arg(request)},
                   {QStringLiteral("kind"), kind}, {QStringLiteral("name"), name.left(100)},
                   {QStringLiteral("details"), details.left(500)}, {QStringLiteral("tier"), 0},
                   {QStringLiteral("rect"), QVariantList{anchor.x(), anchor.y(), anchor.width(), anchor.height()}}};
    if (kind_ == 3) draft_.card.insert(QStringLiteral("skill"), true);
    if (kind_ == 2 && health > 0) draft_.card.insert(QStringLiteral("health"), health);
    draft_.until = QDateTime::currentMSecsSinceEpoch() + 60000;
    std::erase_if(entries_, [target = draft_.target](const Entry& entry) {
        return entry.target.contains(target.center()) && target.contains(entry.target.center());
    });
    if (entries_.size() >= 12) entries_.erase(entries_.begin());
    entries_.push_back(std::move(draft_));
    validation_.start();
    check();
    Q_EMIT status(tr("已识别 %1，电脑可在标记处查看。").arg(name));
}

void MobileCardCapture::check() {
    if (entries_.empty() || checking_ || busy_) return;
    const auto frame = frames_->latest();
    if (frame.empty()) {
        clear();
        return;
    }
    checking_ = true;
    worker_.start([this, frame, entries = entries_, request = request_]() mutable {
        const auto picture = mobileCaptureImage(frame);
        const auto now = QDateTime::currentMSecsSinceEpoch();
        std::erase_if(entries, [&](const Entry& entry) {
            return now >= entry.until || picture.size() != entry.pictureSize ||
                   !stillShowing(entry.reference, thumbnail(cropFrom(picture, entry.referenceRect)));
        });
        QMetaObject::invokeMethod(this, [this, request, entries = std::move(entries)]() mutable {
            checkFinished(request, std::move(entries));
        }, Qt::QueuedConnection);
    });
}

void MobileCardCapture::checkFinished(qint64 request, std::vector<Entry> remaining) {
    checking_ = false;
    if (request != request_) return;
    entries_ = std::move(remaining);
    if (entries_.empty()) {
        validation_.stop();
        if (std::exchange(sent_, false)) Q_EMIT cardsUpdated({}, frames_->verifiedFrame(false));
        return;
    }
    QVariantList cards;
    for (const auto& entry : entries_) cards.append(entry.card);
    const double frame = frames_->verifiedFrame(true);
    if (frame <= 0) return;
    sent_ = true;
    Q_EMIT cardsUpdated(cards, frame);
}

void MobileCardCapture::clear() {
    ++request_;
    ++automaticGeneration_;
    validation_.stop();
    deadline_.stop();
    worker_.clear();
    busy_ = false;
    checking_ = false;
    draft_ = {};
    entries_.clear();
    lastScan_ = {};
    automaticCards_.clear();
    automaticDirty_ = false;
    lastAutomaticPost_.invalidate();
    const bool clearAutomatic = std::exchange(automaticPublished_, false);
    if (std::exchange(sent_, false) || clearAutomatic)
        Q_EMIT cardsUpdated({}, frames_->verifiedFrame(false));
}
