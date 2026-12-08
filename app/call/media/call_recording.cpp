#include "call_controller.h"

#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>

#include <utility>

#include "chat/attachments.h"
#include "librats/util/logger.h"
#ifdef Q_OS_WIN
#include "../../../engine/src/windows/desktop_duplication.h"
#include "../../../engine/src/windows/graphics_capture.h"
#endif

namespace ratcast::app {

void CallController::startRecording(bool video) {
    start_recording(video, video ? environment_.videos : environment_.music, false);
}

void CallController::recordGame(const QUrl& folder) { recordGameWithSound(folder, false); }

void CallController::recordGameWithSound(const QUrl& folder, bool sound) {
    recordGameConfigured(folder, sound, 1080, QStringLiteral("mp4"));
}

void CallController::recordGameConfigured(const QUrl& folder, bool sound, int lines,
                                          const QString& format, bool roomVoice) {
    const QString path = folder.isEmpty()
                             ? QDir(environment_.videos).filePath(QStringLiteral("Bazaar Spectate"))
                             : folder.toLocalFile();
    const uint32_t resolution = lines == 720 || lines == 1440 ? uint32_t(lines) : 1080;
    const MediaContainer container =
        format == QStringLiteral("mkv") ? MediaContainer::Matroska : MediaContainer::Mp4;
    start_recording(true, path, true, sound, resolution, container, roomVoice);
}

void CallController::start_recording(bool video, const QString& folder, bool gameOnly,
                                     bool gameSound, uint32_t lines, MediaContainer container,
                                     bool roomVoice) {
    if (!call_ || !recording_.isEmpty()) return;
    if (folder.isEmpty() || !QDir().mkpath(folder)) {
        set_notice(tr("There is no folder to keep a recording in."));
        return;
    }
    std::unique_ptr<VideoSource> source;
#ifdef Q_OS_WIN
    if (gameOnly && sharing_ && game_record_window_ != 0) {
        const auto window = reinterpret_cast<HWND>(game_record_window_);
        const ScreenCaptureOptions capture{.monitors = false, .gpu = true};
        auto captured = gameCaptureCropped() ? dxgi::duplicate_game_window(window, capture)
                                             : wgc::capture_window(window, capture);
        if (!captured) {
            set_notice(QStringLiteral("无法采集游戏窗口进行本地录制。"));
            return;
        }
        source = std::move(*captured);
    }
#endif
    const QString extension =
        video ? (container == MediaContainer::Mp4 ? QStringLiteral("mp4") : QStringLiteral("mkv"))
              : QStringLiteral("opus");
    const QString name =
        (gameOnly ? QStringLiteral("Bazaar Spectate %1.%2") : QStringLiteral("ratcast %1.%2"))
            .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH-mm-ss")),
                 extension);
    const QString path = free_path(folder, name);
    if (Result<void> started =
            call_->record({.kind = video ? RecordingKind::Video : RecordingKind::Sound,
                           .path = path.toStdString(),
                           .video_only = gameOnly && !gameSound && !roomVoice,
                           .game_audio_only = gameOnly && gameSound && !roomVoice,
                           .voice_only = gameOnly && roomVoice && !gameSound,
                           .video_container = container,
                           .local_lines = lines},
                          std::move(source));
        !started) {
        set_notice(tr("The recording cannot begin: %1 cannot be written.")
                       .arg(QDir::toNativeSeparators(path)));
        return;
    }
    LOG_INFO("app", "recording " << (video ? "the room" : "the room's sound") << " into "
                                 << path.toStdString());
    recording_ = video ? QStringLiteral("video") : QStringLiteral("sound");
    recording_path_ = path;
    recording_time_ = 0;
    recording_size_.clear();
    recording_timer_.start();
    Q_EMIT recordingChanged();
    Q_EMIT recordingTimeChanged();
}

void CallController::stopRecording() { finish_recording(); }

void CallController::showRecorded() {
    if (!recorded_.isEmpty()) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(recorded_).path()));
    }
}

void CallController::update_recording() {
    const std::optional<RecorderStats> stats = call_ ? call_->recording() : std::nullopt;
    if (!stats) return;
    if (stats->failed) {
        finish_recording(tr("The recording stopped: %1 cannot be written any more.")
                             .arg(QDir::toNativeSeparators(QString::fromStdString(stats->path))));
        return;
    }
    recording_time_ =
        int(std::chrono::duration_cast<std::chrono::seconds>(stats->recorded).count());
    recording_size_ = size_text(stats->bytes);
    Q_EMIT recordingTimeChanged();
}

void CallController::finish_recording(QString notice) {
    if (recording_.isEmpty()) return;
    recording_timer_.stop();
    const Result<void> stopped = call_ ? call_->stop_recording() : Result<void>{};
    if (!stopped && notice.isEmpty()) {
        notice = tr("The recording stopped: %1 cannot be written any more.")
                     .arg(QDir::toNativeSeparators(recording_path_));
    }
    recording_.clear();
    recording_time_ = 0;
    recording_size_.clear();
    if (!notice.isEmpty()) set_notice(std::move(notice));
    // A recording of pictures that never had any made no file.
    if (QFileInfo::exists(recording_path_)) {
        recorded_ = recording_path_;
        Q_EMIT recordedChanged();
    }
    Q_EMIT recordingChanged();
    Q_EMIT recordingTimeChanged();
}

}  // namespace ratcast::app
