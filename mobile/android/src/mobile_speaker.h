#pragma once

#include "ratcast/engine/audio_device.h"

#include <QObject>
#include <QTimer>

#include <algorithm>
#include <memory>
#include <mutex>
#include <utility>

// Physical device operations stay on the Android audio worker. Stop detaches
// the callbacks before enqueueing device close so the caller can leave a room.
class MobileSpeaker final : public ratcast::AudioOutput {
public:
    MobileSpeaker(QObject& worker, std::unique_ptr<ratcast::AudioOutput> output)
        : worker_(worker), state_(std::make_shared<State>(std::move(output))) {}

    ~MobileSpeaker() override { stop(); }

    const ratcast::AudioFormat& format() const noexcept override { return state_->output->format(); }

    ratcast::Result<void> start(Pull pull, EndHandler ended) override {
        if (delivery_ || !pull) return ratcast::fail(ratcast::Errc::InvalidArgument);
        auto delivery = std::make_shared<Delivery>();
        delivery->pull = std::move(pull);
        delivery->ended = std::move(ended);
        delivery_ = delivery;
        QMetaObject::invokeMethod(&worker_, [state = state_, delivery, worker = &worker_] {
            if (!connected(delivery)) return;
            state->current = delivery;
            play(*state, delivery, *worker);
        }, Qt::QueuedConnection);
        return {};
    }

    void stop() override {
        const auto delivery = std::exchange(delivery_, {});
        if (!delivery) return;
        {
            std::lock_guard lock(delivery->mutex);
            delivery->pull = {};
            delivery->ended = {};
        }
        QMetaObject::invokeMethod(&worker_, [state = state_, delivery] {
            if (state->current != delivery) return;
            state->output->stop();
            state->current.reset();
        }, Qt::QueuedConnection);
    }

    std::function<void()> recovery() const {
        return [weak = std::weak_ptr(state_), worker = &worker_] {
            QMetaObject::invokeMethod(worker, [weak, worker] {
                const auto state = weak.lock();
                if (!state || !state->current || !connected(state->current)) return;
                const auto delivery = state->current;
                state->output->stop();
                if (connected(delivery)) play(*state, delivery, *worker);
            }, Qt::QueuedConnection);
        };
    }

private:
    struct Delivery {
        std::mutex mutex;
        Pull pull;
        EndHandler ended;
        uint64_t generation = 0;
    };
    struct State {
        explicit State(std::unique_ptr<ratcast::AudioOutput> value) : output(std::move(value)) {}
        std::unique_ptr<ratcast::AudioOutput> output;
        std::shared_ptr<Delivery> current;
    };

    static bool connected(const std::shared_ptr<Delivery>& delivery) {
        std::lock_guard lock(delivery->mutex);
        return bool(delivery->pull);
    }

    static void play(State& state, const std::shared_ptr<Delivery>& delivery, QObject& worker) {
        uint64_t generation;
        {
            std::lock_guard lock(delivery->mutex);
            if (!delivery->pull) return;
            generation = ++delivery->generation;
        }
        // Avoid immediate retry loops if Android rejects the physical output.
        const auto report = [delivery, generation, context = &worker](ratcast::Result<void> result) {
            QTimer::singleShot(500, context, [delivery, generation, result] {
                std::lock_guard lock(delivery->mutex);
                if (delivery->generation == generation && delivery->ended) delivery->ended(result);
            });
        };
        const auto result = state.output->start([delivery](std::span<float> out, ratcast::Timestamp at) {
            std::lock_guard lock(delivery->mutex);
            if (delivery->pull) delivery->pull(out, at);
            else std::ranges::fill(out, 0.0f);
        }, report);
        if (!result) report(result);
    }

    QObject& worker_;
    std::shared_ptr<State> state_;
    std::shared_ptr<Delivery> delivery_;
};
