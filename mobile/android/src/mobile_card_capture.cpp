#include "mobile_card_capture.h"
#include "mobile_capture_image.h"
#include "mobile_card_recognizer.h"

#include <QFile>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <utility>

namespace {
// Both viewers expire snapshots after 1450 ms. Leave room for transport
// jitter and a missed scan even when the picture has not changed.
constexpr int refreshCardsMs = 800;
constexpr int minimumPostMs = 210;
const auto previewIndex = QStringLiteral(":/spectate/card-index/card-index.json");

double milliseconds(ratcast::Timestamp stamp) {
    return double(
        std::chrono::duration_cast<std::chrono::milliseconds>(stamp.time_since_epoch()).count());
}

}  // namespace

class MobileCardCapture::Frames {
public:
    class Tap final : public ratcast::VideoSource {
    public:
        Tap(std::unique_ptr<ratcast::VideoSource> source, std::shared_ptr<Frames> frames)
            : source_(std::move(source)),
              frames_(std::move(frames)),
              owner_(++frames_->nextOwner_) {}
        ~Tap() override { stop(); }

        ratcast::Result<void> start(Sink sink, EndHandler ended) override {
            if (started_ || frames_->stopping()) return ratcast::fail(ratcast::Errc::Unavailable);
            frames_->replace(owner_, std::move(sink), std::move(ended));
            const auto started = source_->start(
                [frames = frames_, owner = owner_](ratcast::VideoFrame frame) {
                    frames->record(owner, std::move(frame));
                },
                [frames = frames_, owner = owner_](ratcast::Result<void> result) {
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
        std::unique_lock lock(mutex_, std::try_to_lock);
        if (!lock || hostUiVisible_ || lastVisibility_ != visibility_) return {};
        return last_;
    }

    bool stopping() const { return *pendingStops_ != 0; }

    void setHostUiVisible(bool visible) {
        if (hostUiVisible_.exchange(visible) != visible) ++visibility_;
    }

    double verifiedFrame(bool refresh) {
        using namespace std::chrono_literals;
        std::lock_guard lock(mutex_);
        if (!sink_ || hostUiVisible_ || last_.empty() || lastVisibility_ != visibility_) return 0;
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
    void replace(quint64 owner, ratcast::VideoSource::Sink sink,
                 ratcast::VideoSource::EndHandler ended) {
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
        const quint64 visibility = visibility_;
        if (hostUiVisible_ || owner_ != owner || !sink_ || frame.capture_time() <= publishedAt_)
            return;
        std::swap(last_, frame);
        lastVisibility_ = visibility;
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
        QThreadPool::globalInstance()->start(
            [source = std::move(source), pending = pendingStops_]() mutable {
                source->stop();
                source.reset();
                --*pending;
            });
    }

    std::mutex mutex_;
    std::atomic<quint64> nextOwner_ = 0;
    quint64 owner_ = 0;
    std::atomic_bool hostUiVisible_ = true;
    std::atomic<quint64> visibility_ = 0;
    quint64 lastVisibility_ = 0;
    ratcast::VideoFrame last_;
    ratcast::Timestamp publishedAt_;
    ratcast::VideoSource::Sink sink_;
    ratcast::VideoSource::EndHandler ended_;
    std::shared_ptr<std::atomic_int> pendingStops_ = std::make_shared<std::atomic_int>(0);
};

MobileCardCapture::MobileCardCapture(QObject* parent)
    : QObject(parent), frames_(std::make_shared<Frames>()) {
    automaticWorker_.setMaxThreadCount(1);
    automaticWorker_.setThreadPriority(QThread::LowPriority);
    automaticTimer_.setTimerType(Qt::PreciseTimer);
    automaticTimer_.setInterval(100);
    connect(&automaticTimer_, &QTimer::timeout, this, &MobileCardCapture::scanAutomatically);
}

MobileCardCapture::~MobileCardCapture() { automaticWorker_.waitForDone(); }

std::function<MobileCardCapture::Source(MobileCardCapture::Source)> MobileCardCapture::sourceTap()
    const {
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
    if (sharing && !sharing_) {
        failedReads_ = 0;
        automaticScanMs_ = -1;
    }
    sharing_ = sharing;
    if (!sharing) clear();
    if (sharing && !hostUiVisible_ && QFile::exists(previewIndex)) {
        if (!automaticTimer_.isActive()) automaticTimer_.start();
    } else {
        automaticTimer_.stop();
    }
}

void MobileCardCapture::warmAutomatic() {
    if (warmRequested_ || !QFile::exists(previewIndex)) return;
    warmRequested_ = true;
    automaticWorker_.start([this] {
        if (!recognizer_) recognizer_ = std::make_unique<MobileCardRecognizer>(previewIndex);
    });
}

void MobileCardCapture::scanAutomatically() {
    if (automaticPending_) return;
    const auto frame = frames_->latest();
    if (frame.empty()) return;
    if (frame.capture_time() == lastScan_) {
        if (automaticDirty_)
            publishAutomatic(automaticFrame_);
        else if (!automaticCards_.isEmpty() && lastAutomaticPost_.elapsed() >= refreshCardsMs) {
            automaticPending_ = true;
            automaticWorker_.start([this, generation = automaticGeneration_] {
                const double frame = frames_->verifiedFrame(true);
                QMetaObject::invokeMethod(
                    this,
                    [this, generation, frame] {
                        automaticPending_ = false;
                        if (generation == automaticGeneration_ && sharing_ && !hostUiVisible_)
                            publishAutomatic(frame);
                    },
                    Qt::QueuedConnection);
            });
        }
        return;
    }
    lastScan_ = frame.capture_time();
    automaticPending_ = true;
    automaticWorker_.start([this, frame, generation = automaticGeneration_] {
        QElapsedTimer duration;
        duration.start();
        if (!recognizer_) recognizer_ = std::make_unique<MobileCardRecognizer>(previewIndex);
        const auto picture = mobileCaptureImage(frame, 960);
        auto cards = recognizer_->available() ? recognizer_->read(picture) : QVariantList{};
        const auto frameTime = milliseconds(frame.capture_time());
        const auto elapsed =
            picture.isNull() || !recognizer_->available() ? -1 : duration.elapsed();
        QMetaObject::invokeMethod(
            this,
            [this, generation, frameTime, cards = std::move(cards), elapsed]() mutable {
                automaticFinished(generation, frameTime, std::move(cards), elapsed);
            },
            Qt::QueuedConnection);
    });
}

void MobileCardCapture::automaticFinished(qint64 generation, double frame, QVariantList cards,
                                          qint64 elapsed) {
    automaticPending_ = false;
    if (generation != automaticGeneration_ || !sharing_ || hostUiVisible_) return;
    if (elapsed < 0) {
        ++failedReads_;
        lastScan_ = {};
        return;
    }
    if (elapsed > 700 && milliseconds(frames_->latest().capture_time()) > frame + 300) return;
    automaticScanMs_ = elapsed;
    automaticCount_ = cards.size();
    const int nextInterval = int(std::clamp(elapsed * 2, qint64(100), qint64(400)));
    if (automaticTimer_.interval() != nextInterval) automaticTimer_.setInterval(nextInterval);
    if (cards != automaticCards_) automaticDirty_ = true;
    automaticCards_ = std::move(cards);
    automaticFrame_ = frame;
    if (!automaticDirty_ && lastAutomaticPost_.isValid() &&
        lastAutomaticPost_.elapsed() < refreshCardsMs)
        return;
    publishAutomatic(frame);
}

void MobileCardCapture::publishAutomatic(double frame) {
    if (frame <= 0) return;
    if (automaticCards_.isEmpty() && !automaticPublished_) {
        automaticDirty_ = false;
        return;
    }
    if (lastAutomaticPost_.isValid() && lastAutomaticPost_.elapsed() < minimumPostMs) return;
    automaticPublished_ = !automaticCards_.isEmpty();
    automaticDirty_ = false;
    lastAutomaticPost_.start();
    Q_EMIT cardsUpdated(automaticCards_, frame);
}

QString MobileCardCapture::automaticReport() const {
    if (failedReads_ == 0 && automaticScanMs_ < 0) return {};
    QString report;
    if (automaticScanMs_ >= 0)
        report =
            tr("自动查卡　最近 %1 毫秒，命中 %2 张").arg(automaticScanMs_).arg(automaticCount_);
    if (failedReads_) report += tr("　读取画面或图鉴失败 %1 次").arg(failedReads_);
    return report;
}

bool MobileCardCapture::captureStopping() const { return frames_->stopping(); }

void MobileCardCapture::clear() {
    ++automaticGeneration_;
    lastScan_ = {};
    automaticCards_.clear();
    automaticDirty_ = false;
    lastAutomaticPost_.invalidate();
    if (std::exchange(automaticPublished_, false)) Q_EMIT cardsUpdated({}, 0);
}
