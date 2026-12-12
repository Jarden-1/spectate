#include "mobile_encoder.h"

#include <QCoreApplication>
#include <QThreadPool>

#include <chrono>
#include <iostream>
#include <semaphore>
#include <utility>

using namespace std::chrono_literals;

namespace {
std::binary_semaphore entered{0};
std::binary_semaphore resume{0};

class SlowEncoder final : public ratcast::VideoEncoder {
public:
    explicit SlowEncoder(bool surface = false) { info_.gpu_input = surface; }
    ~SlowEncoder() override {
        if (info_.gpu_input) return;
        entered.release();
        (void)resume.try_acquire_for(3s);
    }
    const ratcast::VideoEncoderInfo& info() const noexcept override { return info_; }
    ratcast::Result<void> encode(const ratcast::VideoFrame&, bool, Sink sink) override {
        if (info_.gpu_input) {
            if (std::exchange(first_, false)) {
                sink({});
                return {};
            }
            (void)resume.try_acquire_for(4s);
            sink({});
        }
        return {};
    }
    ratcast::Result<void> flush(Sink) override { return {}; }
    void set_bitrate(uint32_t) override {}

private:
    bool first_ = true;
    ratcast::VideoEncoderInfo info_{};
};
}  // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    auto encoder = std::make_unique<MobileEncoder>(std::make_unique<SlowEncoder>());
    const auto start = std::chrono::steady_clock::now();
    encoder.reset();
    const auto elapsed = std::chrono::steady_clock::now() - start;
    const bool deferred = entered.try_acquire_for(2s) && MobileEncoder::stopping();
    resume.release();
    QThreadPool::globalInstance()->waitForDone();
    std::cout << "Release request: "
              << std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count()
              << " us, deferred: " << deferred << '\n';
    if (!deferred || elapsed > 500ms || MobileEncoder::stopping()) return 1;
    encoder = std::make_unique<MobileEncoder>(std::make_unique<SlowEncoder>(true));
    int delivered = 0;
    if (!encoder->encode({}, true, [&](ratcast::EncodedVideo&&) { ++delivered; }) || delivered != 1)
        return 2;
    delivered = 0;
    const auto before = std::chrono::steady_clock::now();
    const auto result = encoder->encode({}, true, [&](ratcast::EncodedVideo&&) { ++delivered; });
    const bool timedOut = !result && MobileEncoder::stalled();
    encoder.reset();
    const auto wait = std::chrono::steady_clock::now() - before;
    resume.release();
    QThreadPool::globalInstance()->waitForDone();
    std::cout << "Blocked encode: "
              << std::chrono::duration_cast<std::chrono::milliseconds>(wait).count()
              << " ms, late frames: " << delivered << std::endl;
    return !timedOut || wait > 1500ms || delivered || MobileEncoder::stalled() ||
           MobileEncoder::stopping();
}
