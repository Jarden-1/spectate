#include "mobile_encoder.h"

#include <QThread>
#include <QThreadPool>

#include <atomic>
#include <chrono>
#include <future>
#include <utility>
#include <vector>

namespace {
std::atomic_int pendingReleases{0};
std::atomic_int blockedEncoders{0};
}  // namespace

// The publisher joins its encode thread synchronously on stop. The hardware
// worker may outlive that join, so only return owned data across the boundary.
struct MobileEncoder::Worker {
    struct Output {
        ratcast::Result<void> result;
        std::vector<ratcast::EncodedVideo> frames;
    };

    std::unique_ptr<ratcast::VideoEncoder> codec;
    QObject target;
    QThread thread;
    bool first = true;
    bool timedOut = false;
    uint32_t bitrate = 0;

    explicit Worker(std::unique_ptr<ratcast::VideoEncoder> encoder) : codec(std::move(encoder)) {
        target.moveToThread(&thread);
        thread.start();
    }

    ratcast::Result<void> submit(ratcast::VideoFrame picture, bool keyframe, bool flush,
                                 Sink sink) {
        if (timedOut) return ratcast::fail(ratcast::Errc::Unavailable);
        auto reply = std::make_shared<std::promise<Output>>();
        auto ready = reply->get_future();
        QMetaObject::invokeMethod(
            &target,
            [this, reply, picture = std::move(picture), keyframe, flush,
             rate = std::exchange(bitrate, 0u)] {
                Output out;
                auto collect = [&out](ratcast::EncodedVideo&& frame) {
                    out.frames.push_back(std::move(frame));
                };
                if (rate) codec->set_bitrate(rate);
                out.result =
                    flush ? codec->flush(collect) : codec->encode(picture, keyframe, collect);
                reply->set_value(std::move(out));
            },
            Qt::QueuedConnection);
        // MediaCodec allows a full second for its first output.
        const auto limit = std::chrono::milliseconds(first ? 1600 : 900);
        if (ready.wait_for(limit) != std::future_status::ready) {
            timedOut = true;
            ++blockedEncoders;
            return ratcast::fail(ratcast::Errc::Unavailable);
        }
        auto out = ready.get();
        if (!out.frames.empty()) first = false;
        for (auto& frame : out.frames) sink(std::move(frame));
        return out.result;
    }

    void finish() {
        QMetaObject::invokeMethod(
            &target,
            [this] {
                codec.reset();
                target.moveToThread(nullptr);
                thread.quit();
            },
            Qt::QueuedConnection);
        thread.wait();
        if (timedOut) --blockedEncoders;
    }
};

MobileEncoder::MobileEncoder(std::unique_ptr<ratcast::VideoEncoder> encoder)
    : info_(encoder->info()), encoder_(std::move(encoder)) {
    if (info_.gpu_input) worker_ = std::make_shared<Worker>(std::move(encoder_));
}

ratcast::Result<void> MobileEncoder::encode(const ratcast::VideoFrame& picture, bool keyframe,
                                            Sink sink) {
    if (!worker_) return encoder_->encode(picture, keyframe, sink);
    // A borrowed CPU view cannot be retained beyond this call.
    if (!picture.empty() && !picture.gpu()) return ratcast::fail(ratcast::Errc::InvalidArgument);
    return worker_->submit(picture, keyframe, false, sink);
}

void MobileEncoder::set_bitrate(uint32_t bitrate) {
    if (worker_)
        worker_->bitrate = bitrate;
    else
        encoder_->set_bitrate(bitrate);
}

ratcast::Result<void> MobileEncoder::flush(Sink sink) {
    return worker_ ? worker_->submit({}, false, true, sink) : encoder_->flush(sink);
}

MobileEncoder::~MobileEncoder() {
    if (!QThread::isMainThread() && !worker_) return;
    ++pendingReleases;
    QThreadPool::globalInstance()->start(
        [worker = std::move(worker_), encoder = std::move(encoder_)]() mutable {
            if (worker) worker->finish();
            worker.reset();
            encoder.reset();
            --pendingReleases;
        });
}

bool MobileEncoder::stopping() { return pendingReleases.load() != 0; }
bool MobileEncoder::stalled() { return blockedEncoders.load() != 0; }
