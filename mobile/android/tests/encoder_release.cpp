#include "mobile_encoder.h"

#include <QCoreApplication>
#include <QThreadPool>

#include <chrono>
#include <iostream>
#include <semaphore>

using namespace std::chrono_literals;

namespace {
std::binary_semaphore entered{0};
std::binary_semaphore resume{0};

class SlowEncoder final : public ratcast::VideoEncoder {
public:
    ~SlowEncoder() override {
        entered.release();
        (void)resume.try_acquire_for(3s);
    }
    const ratcast::VideoEncoderInfo& info() const noexcept override { return info_; }
    ratcast::Result<void> encode(const ratcast::VideoFrame&, bool, Sink) override { return {}; }
    ratcast::Result<void> flush(Sink) override { return {}; }
    void set_bitrate(uint32_t) override {}

private:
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
    std::cout << "Release request: " << std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count()
              << " us, deferred: " << deferred << '\n';
    return !deferred || elapsed > 500ms || MobileEncoder::stopping();
}
