#include "call_controller.h"

#include <QGuiApplication>
#include <QMetaObject>
#include <QVariantMap>
#ifdef Q_OS_ANDROID
#include <QPermissions>
#endif

#include <mutex>
#include <tuple>
#include <utility>

#include "librats/util/logger.h"

namespace ratcast::app {
namespace {

const QString kShareSize = QStringLiteral("share/size");
const QString kShareFrameRate = QStringLiteral("share/frameRate");
const QStringList kShareSizes = {QStringLiteral("auto"), QStringLiteral("original"),
                                 QStringLiteral("1440"), QStringLiteral("1080"),
                                 QStringLiteral("720")};
const QList<int> kShareFrameRates = {60, 30};

/// A shareSize as ScreenShareConfig has it: the most lines, and whether fewer
/// as the path and the computer need.
std::pair<uint32_t, bool> lines_of(const QString& size) {
    if (size == QStringLiteral("auto")) return {0, true};
    if (size == QStringLiteral("original")) return {0, false};
    return {size.toUInt(), false};
}

}  // namespace

void CallController::setSharePreview(VideoView* view) {
    if (view == share_preview_view_) return;
    share_preview_view_ = view;
    // None: nothing taken or made small for it.
    if (share_preview_) share_preview_->set_sink(view ? view->sink() : VideoView::Sink{});
    Q_EMIT sharePreviewChanged();
}

void CallController::share(bool window, bool sound) {
    if (state_ != State::InRoom || choosing_) return;
    set_notice({});
    // Sharing, another in place of what is shared: the sound shared goes on,
    // none opened beside it.
    const bool switching = sharing_;
    ScreenShareConfig config;
    config.window = window;
    config.sound = sound && !switching;
    std::tie(config.max_lines, config.adapt_size) = lines_of(share_size_);
    config.video.frame_rate_num = uint32_t(share_frame_rate_);
#ifdef Q_OS_ANDROID
    // What the applications play is heard only with the microphone's leave:
    // without it, the screen alone.
    if (qApp->checkPermission(QMicrophonePermission{}) != Qt::PermissionStatus::Granted)
        config.sound = false;
#endif
    // No data_dir: the desktop asks every time, as a room's member chooses
    // anew what to show. A choice kept would stand for the dialog for good.
    // Where the desktop has no dialog (X11), the screens or the windows are
    // offered here (screenChoices) and the dialog's thread waits for the
    // answer.
    auto answer = std::make_shared<ScreenAnswer>();
    screen_answer_ = answer;
    config.choose = [this, generation = generation_, answer](
                        const std::vector<ScreenChoice>& choices,
                        std::stop_token cancel) -> std::optional<size_t> {
        QVariantList offered;
        for (const ScreenChoice& choice : choices) {
            offered.push_back(QVariantMap{
                {QStringLiteral("name"), QString::fromStdString(choice.name)},
                {QStringLiteral("window"), choice.window},
                {QStringLiteral("program"), QString::fromStdString(choice.program)},
                {QStringLiteral("x"), choice.x},
                {QStringLiteral("y"), choice.y},
                {QStringLiteral("width"), choice.width},
                {QStringLiteral("height"), choice.height},
                {QStringLiteral("primary"), choice.primary},
            });
        }
        QMetaObject::invokeMethod(
            this,
            [this, generation, offered, answer] {
                if (generation != generation_ || !choosing_) return;
                std::unique_lock lock(answer->mutex);
                if (answer->answer) return;  // called off meanwhile
                lock.unlock();
                set_screen_choices(offered);
            },
            Qt::QueuedConnection);
        std::unique_lock lock(answer->mutex);
        answer->answered.wait(lock, cancel, [&] { return answer->answer.has_value(); });
        return answer->answer.value_or(std::nullopt);
    };
    set_choosing(true);
    // The desktop's dialog waits on the user: off the GUI thread. The last
    // one has said its say: assigning joins it.
    dialog_ = std::jthread([this, generation = generation_, config, switching,
                            open = environment_.open_share](std::stop_token cancel) {
        auto sources = std::make_shared<Result<ScreenShareSources>>(open(config, cancel));
        QMetaObject::invokeMethod(
            this,
            [this, generation, config, switching, sources] {
                share_opened(generation, config, switching, std::move(*sources));
            },
            Qt::QueuedConnection);
    });
}

void CallController::share_opened(uint64_t generation, const ScreenShareConfig& config,
                                  bool switching, Result<ScreenShareSources> sources) {
    if (generation != generation_) return;  // left meanwhile
    set_choosing(false);
    if (!sources) {
        if (sources.error() != Errc::Cancelled) {
            set_notice(tr("The screen cannot be shared (%1).")
                           .arg(QString::fromLatin1(to_string(sources.error()))));
        }
        return;
    }
    // A switch whose share ended meanwhile (stopped, or its window closed)
    // has nothing to switch: the user shares again if they want to.
    if (switching && !sharing_) return;
    sources->pictures = previewed(std::move(sources->pictures));
    const Result<void> shared = switching
                                    ? switch_screen_share(*call_, std::move(*sources))
                                    : publish_screen_share(*call_, std::move(*sources), config);
    if (!shared) {
        set_notice(tr("The screen cannot be shared (%1).")
                       .arg(QString::fromLatin1(to_string(shared.error()))));
        if (!sharing_) share_preview_.reset();
        return;
    }
    set_sharing(true);
}

std::unique_ptr<VideoSource> CallController::previewed(std::unique_ptr<VideoSource> pictures) {
    if (!share_preview_) {
        share_preview_ = std::make_shared<Preview>();
        if (share_preview_view_) share_preview_->set_sink(share_preview_view_->sink());
    }
    return with_preview(std::move(pictures), [preview = share_preview_](const VideoFrame& picture) {
        preview->take(picture);
    });
}

void CallController::stop_share() {
    unpublish_screen_share(*call_);
    share_preview_.reset();
    if (share_preview_view_) share_preview_view_->clear();
    set_sharing(false);
    game_process_ = 0;
    game_record_window_ = 0;
    if (std::exchange(game_sound_, false)) Q_EMIT gameSoundChanged();
}

// ── How a share is sent ─────────────────────────────────────────────────────
//
// Kept in the settings as share/size and share/frameRate.

void CallController::load_share_settings() {
    QString size = QStringLiteral("auto");
    int frames = 60;
    if (environment_.settings) {
        const std::unique_ptr<QSettings> settings = environment_.settings();
        size = settings->value(kShareSize, size).toString();
        frames = settings->value(kShareFrameRate, frames).toInt();
    }
    if (!kShareSizes.contains(size)) size = QStringLiteral("auto");
    if (!kShareFrameRates.contains(frames)) frames = 60;
    if (size != share_size_) {
        share_size_ = size;
        Q_EMIT shareSizeChanged();
    }
    if (frames != share_frame_rate_) {
        share_frame_rate_ = frames;
        Q_EMIT shareFrameRateChanged();
    }
}

void CallController::setShareSize(const QString& size) {
    if (size == share_size_ || !kShareSizes.contains(size)) return;
    share_size_ = size;
    LOG_INFO("app", "a share sent at " << size.toStdString());
    if (environment_.settings) environment_.settings()->setValue(kShareSize, size);
    Q_EMIT shareSizeChanged();
    if (sharing_ && call_) {
        const auto [lines, adapt] = lines_of(size);
        (void)set_screen_share_size(*call_, lines, adapt);
    }
}

void CallController::setShareFrameRate(int frames) {
    if (frames == share_frame_rate_ || !kShareFrameRates.contains(frames)) return;
    share_frame_rate_ = frames;
    if (environment_.settings) environment_.settings()->setValue(kShareFrameRate, frames);
    Q_EMIT shareFrameRateChanged();
}

void CallController::chooseScreen(int index) {
    if (!choosing_ || !screen_answer_) return;
    {
        std::lock_guard lock(screen_answer_->mutex);
        if (screen_answer_->answer) return;  // answered already
        screen_answer_->answer = index >= 0 && index < screen_choices_.size()
                                     ? std::optional<size_t>(size_t(index))
                                     : std::nullopt;
    }
    screen_answer_->answered.notify_all();
    set_screen_choices({});
}

void CallController::stopSharing() {
    if (choosing_) {
        chooseScreen(-1);        // ours, if it is the one asking
        dialog_.request_stop();  // its answer, Cancelled, ends it
        return;
    }
    if (sharing_) stop_share();
}

void CallController::set_sharing(bool sharing) {
    if (sharing == sharing_) return;
    sharing_ = sharing;
    if (!sharing_) {
        active_spectate_frame_rate_ = 0;
        active_spectate_lines_ = 0;
        active_spectate_bitrate_mbps_ = 8;
        ++spectate_share_revision_;
        spectate_frame_rate_pending_ = false;
        spectate_quality_hint_ = {};
    }
    tell_in_room();
    Q_EMIT sharingChanged();
}

void CallController::set_choosing(bool choosing) {
    if (!choosing) set_screen_choices({});
    if (choosing == choosing_) return;
    choosing_ = choosing;
    Q_EMIT choosingChanged();
}

void CallController::set_screen_choices(QVariantList choices) {
    if (choices.isEmpty() && screen_choices_.isEmpty()) return;
    screen_choices_ = std::move(choices);
    Q_EMIT screenChoicesChanged();
}

}  // namespace ratcast::app
