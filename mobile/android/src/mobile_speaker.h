#pragma once

#include "ratcast/engine/audio_device.h"

#include <QObject>

#include <memory>
#include <mutex>
#include <utility>

// Reopen only Android's physical playback device after a recorder transition.
// The caller's mixer, remote subscriptions and volume stay attached.
class MobileSpeaker final : public ratcast::AudioOutput {
public:
    explicit MobileSpeaker(std::unique_ptr<ratcast::AudioOutput> output)
        : state_(std::make_shared<State>(std::move(output))) {}

    ~MobileSpeaker() override { stop(); }

    const ratcast::AudioFormat& format() const noexcept override { return state_->output->format(); }

    ratcast::Result<void> start(Pull pull, EndHandler ended) override {
        std::lock_guard lock(state_->mutex);
        if (state_->pull) return ratcast::fail(ratcast::Errc::InvalidArgument);
        const auto result = state_->output->start(pull, ended);
        if (result) {
            state_->pull = std::move(pull);
            state_->ended = std::move(ended);
        }
        return result;
    }

    void stop() override {
        std::lock_guard lock(state_->mutex);
        if (!state_->pull) return;
        state_->output->stop();
        state_->pull = {};
        state_->ended = {};
    }

    std::function<void()> recovery(QObject& worker) const {
        return [weak = std::weak_ptr(state_), &worker] {
            QMetaObject::invokeMethod(&worker, [weak] {
                const auto state = weak.lock();
                if (!state) return;
                std::lock_guard lock(state->mutex);
                if (!state->pull) return;
                state->output->stop();
                const auto result = state->output->start(state->pull, state->ended);
                if (!result && state->ended) state->ended(result);
            });
        };
    }

private:
    struct State {
        explicit State(std::unique_ptr<ratcast::AudioOutput> value) : output(std::move(value)) {}
        std::mutex mutex;
        std::unique_ptr<ratcast::AudioOutput> output;
        Pull pull;
        EndHandler ended;
    };
    std::shared_ptr<State> state_;
};
