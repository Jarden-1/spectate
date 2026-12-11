#pragma once

#include "ratcast/engine/audio_source.h"

#include <QObject>
#include <memory>
#include <mutex>
#include <utility>

// Keep Android's blocking AAudio open/close calls on one worker. Stopping
// disconnects the publisher first, so old samples cannot reach a new stream.
class MobileMicrophone final : public ratcast::AudioSource {
public:
    MobileMicrophone(QObject& worker, std::unique_ptr<ratcast::AudioSource> device)
        : worker_(worker), state_(std::make_shared<State>(std::move(device))) {}

    ~MobileMicrophone() override { stop(); }

    const ratcast::AudioFormat& format() const noexcept override { return state_->device->format(); }

    ratcast::Result<void> start(Sink sink, EndHandler ended) override {
        if (delivery_) return ratcast::fail(ratcast::Errc::InvalidArgument);
        auto delivery = std::make_shared<Delivery>();
        delivery->sink = std::move(sink);
        delivery->ended = std::move(ended);
        delivery_ = delivery;
        QMetaObject::invokeMethod(&worker_, [state = state_, delivery] {
            {
                std::lock_guard lock(delivery->mutex);
                if (!delivery->sink) return;
            }
            auto result = state->device->start([delivery](ratcast::AudioFrame frame) {
                std::lock_guard lock(delivery->mutex);
                if (delivery->sink) delivery->sink(std::move(frame));
            }, [delivery](ratcast::Result<void> result) {
                std::lock_guard lock(delivery->mutex);
                if (delivery->ended) delivery->ended(std::move(result));
            });
            if (!result) {
                std::lock_guard lock(delivery->mutex);
                if (delivery->ended) delivery->ended(std::move(result));
            }
        });
        return {};
    }

    void stop() override {
        const auto delivery = std::exchange(delivery_, {});
        if (!delivery) return;
        {
            std::lock_guard lock(delivery->mutex);
            delivery->sink = {};
            delivery->ended = {};
        }
        QMetaObject::invokeMethod(&worker_, [state = state_] { state->device->stop(); });
    }

private:
    struct Delivery {
        std::mutex mutex;
        Sink sink;
        EndHandler ended;
    };

    struct State {
        explicit State(std::unique_ptr<ratcast::AudioSource> source) : device(std::move(source)) {}
        std::unique_ptr<ratcast::AudioSource> device;
    };

    QObject& worker_;
    std::shared_ptr<State> state_;
    std::shared_ptr<Delivery> delivery_;
};
