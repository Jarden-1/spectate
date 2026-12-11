#pragma once

#include "ratcast/engine/audio_source.h"

#include <QJniObject>
#include <QTimer>

#include <memory>
#include <optional>
#include <vector>

// An Android AudioRecord device. It is opened, read and closed by MobileMicrophone's worker.
class MobileAudioRecord final : public ratcast::AudioSource {
public:
    explicit MobileAudioRecord(ratcast::AudioFormat format);
    ~MobileAudioRecord() override;

    const ratcast::AudioFormat& format() const noexcept override { return format_; }
    ratcast::Result<void> start(Sink sink, EndHandler ended) override;
    void stop() override;

private:
    void read();

    ratcast::AudioFormat format_;
    Sink sink_;
    EndHandler ended_;
    QJniObject record_;
    QJniObject buffer_;
    std::vector<jshort> samples_;
    std::unique_ptr<QTimer> poll_;
    ratcast::Timestamp lastSample_;
    std::optional<ratcast::Timestamp> nextSample_;
};
