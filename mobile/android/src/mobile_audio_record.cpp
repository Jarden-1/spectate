#include "mobile_audio_record.h"

#include <QGuiApplication>
#include <QJniEnvironment>

#include <chrono>
#include <utility>

namespace {
using namespace std::chrono_literals;
constexpr jint kSilenced = -100; // Mobile MicrophoneRecorder.java.
}

MobileAudioRecord::MobileAudioRecord(ratcast::AudioFormat format) : format_(format) {}

MobileAudioRecord::~MobileAudioRecord() { stop(); }

ratcast::Result<void> MobileAudioRecord::start(Sink sink, EndHandler ended) {
    if (record_.isValid()) return ratcast::fail(ratcast::Errc::InvalidArgument);
    const auto context = QNativeInterface::QAndroidApplication::context();
    if (!context.isValid()) return ratcast::fail(ratcast::Errc::Unavailable);
    QJniEnvironment env;
    // Drain up to 40 ms on each tick if the event loop was delayed.
    const size_t count = size_t(format_.sample_rate / 25) * format_.channels;
    buffer_ = QJniObject::fromLocalRef(env->NewShortArray(jsize(count)));
    if (!buffer_.isValid()) return ratcast::fail(ratcast::Errc::Unavailable);
    record_ = QJniObject::callStaticObjectMethod(
        "spectate/mobile/MicrophoneRecorder", "open",
        "(Landroid/content/Context;II)Lspectate/mobile/MicrophoneRecorder;", context.object(),
        jint(format_.sample_rate), jint(format_.channels));
    if (!record_.isValid()) {
        buffer_ = {};
        return ratcast::fail(ratcast::Errc::Unavailable);
    }
    samples_.resize(count);
    sink_ = std::move(sink);
    ended_ = std::move(ended);
    lastSample_ = ratcast::SteadyClock::instance().now();
    poll_ = std::make_unique<QTimer>();
    poll_->setTimerType(Qt::PreciseTimer);
    QObject::connect(poll_.get(), &QTimer::timeout, poll_.get(), [this] { read(); });
    poll_->start(10);
    return {};
}

void MobileAudioRecord::stop() {
    poll_.reset();
    if (record_.isValid()) record_.callMethod<void>("close");
    record_ = {};
    buffer_ = {};
    sink_ = {};
    ended_ = {};
    nextSample_.reset();
}

void MobileAudioRecord::read() {
    const jint count = record_.callMethod<jint>("read", "([S)I", buffer_.object());
    const auto now = ratcast::SteadyClock::instance().now();
    if (count < 0 || (count == 0 && now - lastSample_ > 2s)) {
        poll_->stop();
        auto ended = std::exchange(ended_, {});
        if (ended)
            ended(ratcast::fail(count == kSilenced ? ratcast::Errc::Cancelled
                                                  : ratcast::Errc::Unavailable));
        return;
    }
    if (count == 0 || size_t(count) > samples_.size() || count % format_.channels != 0) return;

    QJniEnvironment env;
    env->GetShortArrayRegion(buffer_.object<jshortArray>(), 0, count, samples_.data());
    const size_t length = size_t(count) / format_.channels;
    auto block = ratcast::MutableAudioFrame::allocate(format_, length);
    auto output = block.samples();
    for (size_t i = 0; i < output.size(); ++i) output[i] = float(samples_[i]) / 32768.0f;

    const auto duration = ratcast::audio_duration(length, format_.sample_rate);
    const auto capture = !nextSample_ || now - *nextSample_ > 200ms ? now - duration : *nextSample_;
    nextSample_ = capture + duration;
    lastSample_ = now;
    sink_(std::move(block).freeze(capture));
}
