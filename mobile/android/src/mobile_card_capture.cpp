#include "mobile_card_capture.h"

#include <QJniEnvironment>
#include <QJniObject>

#include <cmath>
#include <mutex>
#include <utility>

namespace {
bool inPicture(const QRectF& rect) {
    return std::isfinite(rect.x()) && std::isfinite(rect.y()) &&
           std::isfinite(rect.width()) && std::isfinite(rect.height()) &&
           rect.x() >= 0 && rect.y() >= 0 && rect.right() <= 1.001 && rect.bottom() <= 1.001 &&
           rect.width() > 0 && rect.height() > 0;
}

QImage cropFrom(const ratcast::VideoFrame& frame, const QRectF& region) {
    if (frame.empty()) return {};
    auto downloaded = ratcast::download_frame(frame);
    if (!downloaded) return {};
    const auto& picture = *downloaded;
    const auto format = picture.format() == ratcast::PixelFormat::RGBA ? QImage::Format_RGBA8888
        : picture.format() == ratcast::PixelFormat::BGRA ? QImage::Format_ARGB32
                                                        : QImage::Format_Invalid;
    if (format == QImage::Format_Invalid) return {};
    const QImage image(picture.plane(0).data, int(picture.width()), int(picture.height()),
                       qsizetype(picture.plane(0).stride), format);
    const QRectF pixels(region.x() * image.width(), region.y() * image.height(),
                        region.width() * image.width(), region.height() * image.height());
    const auto bounds = pixels.toAlignedRect().intersected(image.rect());
    if (bounds.width() < 32 || bounds.height() < 24) return {};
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
            : source_(std::move(source)), frames_(std::move(frames)) {}
        ~Tap() override { stop(); }

        ratcast::Result<void> start(Sink sink, EndHandler ended) override {
            if (started_) return ratcast::fail(ratcast::Errc::InvalidArgument);
            frames_->replace(this, {});
            const auto started = source_->start([this, sink = std::move(sink)](ratcast::VideoFrame frame) {
                frames_->record(this, frame);
                sink(std::move(frame));
            }, std::move(ended));
            started_ = bool(started);
            if (!started) frames_->finished(this);
            return started;
        }
        void stop() override {
            if (!std::exchange(started_, false)) return;
            source_->stop();
            frames_->finished(this);
        }
        void limit_size(uint32_t lines) override { source_->limit_size(lines); }
        void limit_frame_rate(uint32_t rate) override { source_->limit_frame_rate(rate); }

    private:
        std::unique_ptr<ratcast::VideoSource> source_;
        std::shared_ptr<Frames> frames_;
        bool started_ = false;
    };

    ratcast::VideoFrame latest() {
        std::lock_guard lock(mutex_);
        return last_;
    }

private:
    void replace(const Tap* owner, ratcast::VideoFrame frame) {
        std::lock_guard lock(mutex_);
        owner_ = owner;
        std::swap(last_, frame);
    }
    void record(const Tap* owner, ratcast::VideoFrame frame) {
        std::lock_guard lock(mutex_);
        if (owner_ == owner) std::swap(last_, frame);
    }
    void finished(const Tap* owner) {
        ratcast::VideoFrame old;
        std::lock_guard lock(mutex_);
        if (owner_ != owner) return;
        owner_ = nullptr;
        std::swap(old, last_);
    }

    std::mutex mutex_;
    const Tap* owner_ = nullptr;
    ratcast::VideoFrame last_;
};

MobileCardCapture::MobileCardCapture(QObject* parent) : QObject(parent), frames_(std::make_shared<Frames>()) {
    worker_.setMaxThreadCount(1);
    validation_.setInterval(1100);
    connect(&validation_, &QTimer::timeout, this, &MobileCardCapture::check);
    deadline_.setSingleShot(true);
    connect(&deadline_, &QTimer::timeout, this, [this] {
        const bool pending = busy_;
        clear();
        if (pending) Q_EMIT status(tr("识别超时，请重新框选说明。"));
    });
}

MobileCardCapture::~MobileCardCapture() { worker_.waitForDone(); }

std::function<MobileCardCapture::Source(MobileCardCapture::Source)> MobileCardCapture::sourceTap() const {
    return [frames = frames_](Source source) {
        return std::make_unique<Frames::Tap>(std::move(source), frames);
    };
}

void MobileCardCapture::request(int kind, const QRectF& anchor, const QRectF& crop) {
    if (busy_) {
        Q_EMIT status(tr("正在识别上一条说明。"));
        return;
    }
    if ((kind != 1 && kind != 2) || !inPicture(anchor) || !inPicture(crop)) return;
    clear();
    const auto frame = frames_->latest();
    if (frame.empty()) {
        Q_EMIT status(tr("还没收到共享画面，请稍后重试。"));
        return;
    }
    busy_ = true;
    kind_ = kind;
    anchor_ = anchor;
    crop_ = crop;
    deadline_.start(8000);
    worker_.start([this, frame, crop, request = request_] {
        const QImage image = cropFrom(frame, crop);
        QJniEnvironment env;
        const auto array = image.isNull() ? QJniObject{}
            : QJniObject::fromLocalRef(env->NewByteArray(jsize(image.sizeInBytes())));
        const auto sample = array.isValid() ? thumbnail(image) : QImage{};
        QMetaObject::invokeMethod(this, [this, request, sample] {
            cropFinished(request, sample);
        }, Qt::QueuedConnection);
        if (!array.isValid()) return;
        env->SetByteArrayRegion(array.object<jbyteArray>(), 0, jsize(image.sizeInBytes()),
                                reinterpret_cast<const jbyte*>(image.constBits()));
        QJniObject::callStaticMethod<void>("spectate/mobile/ScreenCardReader", "recognize", "(J[BII)V",
            jlong(request), array.object(), jint(image.width()), jint(image.height()));
    });
}

void MobileCardCapture::cropFinished(qint64 request, QImage sample) {
    if (request != request_) return;
    if (sample.isNull()) {
        clear();
        Q_EMIT status(tr("没能读取说明区域，请放大范围后重试。"));
        return;
    }
    reference_ = std::move(sample);
}

void MobileCardCapture::recognized(qint64 request, const QString& name, const QString& details, int health) {
    if (request != request_ || !busy_) return;
    busy_ = false;
    if (name.isEmpty()) {
        clear();
        Q_EMIT status(tr("没认出名称，请把标题和说明一起框进去。"));
        return;
    }
    card_ = {{QStringLiteral("id"), QStringLiteral("android-detail-%1").arg(request)},
             {QStringLiteral("kind"), kind_ == 1 ? QStringLiteral("item") : QStringLiteral("monster")},
             {QStringLiteral("name"), name.left(100)}, {QStringLiteral("details"), details.left(500)},
             {QStringLiteral("tier"), 0},
             {QStringLiteral("rect"), QVariantList{anchor_.x(), anchor_.y(), anchor_.width(), anchor_.height()}}};
    if (kind_ == 2 && health > 0) card_.insert(QStringLiteral("health"), health);
    deadline_.start(15000);
    validation_.start();
    check();
}

void MobileCardCapture::check() {
    if (card_.isEmpty() || checking_) return;
    const auto frame = frames_->latest();
    if (frame.empty()) {
        clear();
        return;
    }
    checking_ = true;
    worker_.start([this, frame, crop = crop_, request = request_] {
        auto sample = thumbnail(cropFrom(frame, crop));
        QMetaObject::invokeMethod(this, [this, request, sample = std::move(sample)] {
            checkFinished(request, sample);
        }, Qt::QueuedConnection);
    });
}

void MobileCardCapture::checkFinished(qint64 request, const QImage& sample) {
    if (request != request_) return;
    checking_ = false;
    if (!stillShowing(reference_, sample)) {
        if (!sent_) Q_EMIT status(tr("说明画面已变化，请打开说明后重新框选。"));
        clear();
        return;
    }
    if (!sent_) {
        sent_ = true;
        Q_EMIT status(tr("已分享 %1 的说明").arg(card_.value(QStringLiteral("name")).toString()));
    }
    Q_EMIT cardUpdated(card_);
}

void MobileCardCapture::clear() {
    ++request_;
    validation_.stop();
    deadline_.stop();
    worker_.clear();
    busy_ = false;
    checking_ = false;
    reference_ = {};
    card_.clear();
    if (std::exchange(sent_, false)) Q_EMIT cardUpdated({});
}
