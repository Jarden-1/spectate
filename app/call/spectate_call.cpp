#include "call_controller.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSysInfo>
#include <QUuid>
#include <QVersionNumber>

#include <algorithm>
#include <chrono>
#include <map>
#include <utility>

#include "librats/util/logger.h"
#ifdef Q_OS_WIN
#include <tlhelp32.h>
#include "../../engine/src/windows/desktop_duplication.h"
#include "../../engine/src/windows/graphics_capture.h"
#endif

namespace ratcast::app {

QString spectate_diagnostic_tail(const QString& log_path) {
    constexpr qint64 kTailBytes = 256 * 1024;
    constexpr qsizetype kMaxLines = 120;
    QFile log(log_path);
    if (!log.open(QIODevice::ReadOnly)) return {};
    const qint64 start = std::max(qint64{0}, log.size() - kTailBytes);
    if (!log.seek(start)) return {};
    QList<QByteArray> lines = log.read(kTailBytes).split('\n');
    if (start > 0) lines.removeFirst();        // the first line may be partial
    if (!lines.isEmpty()) lines.removeLast();  // the writer may still be appending this line

    // Only export known media diagnostics. Other log categories include
    // free-form device names, room links, local paths, chat and nicknames.
    static const QRegularExpression diagnostic(QStringLiteral(
        R"(\A(\[\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2}\.\d{3}\] \[[A-Z]+ *\] ))"
        R"((?:\[(?:stats|quality|session)\] |)"
        R"(\[app\] (?:ratcast |system: |times are UTC|libraries: |opening room$|)"
        R"(game audio (?:probe (?:Windows [0-9.]+|using default output loopback|invalid window|process access failed: [0-9]+|open failed: [A-Za-z ]+|start failed: [A-Za-z ]+|initialized)|)"
        R"(sharing (?:using default output loopback|blocked by process isolation|open failed: [A-Za-z ]+|publish failed: [A-Za-z ]+|started))$|)"
        R"(game window capture using (?:WGC|guarded DXGI viewport)$|)"
        R"(game share (?:video limit \d+p |switched to )\d+ FPS \d+(?:\.\d+)? Mbit/s$|)"
        R"(game window (?:WGC|DXGI) unavailable: [A-Za-z ]+$)|)"
        R"(\[node\] Peer [0-9a-f]{8} (?:connected|disconnected) \([a-zA-Z ]+\)$|)"
        R"(\[direct\] Room peer [0-9a-f]{8} path (?:relay|direct(?: IPv[46])?)$|)"
        R"(\[call\] (?:(?:no longer )?sending (?:window|sound|camera|voice) \d+$|)"
        R"((?:stopped )?playing (?:window|sound|camera|voice) \d+ \([A-Za-z0-9 ,.x]+\) of [0-9a-f]{8}$)|)"
        R"(\[client\] voice echo reference fell back to room playback$|)"
        R"(\[client\] stream \d+(?: of [0-9a-f]{8}: first picture |: (?:no encoder|no decoder|frame \d+ |a picture failed|pictures of |sent at |playback queue full; (?:using arriving keyframe|requesting keyframe))"
        R"((?:, queued \d+, arrival span \d+ ms, capture span \d+ ms, last decode (?:\d+|-1) ms)?$))|)"
        R"(\[engine\] (?:process audio activation (?:timed out|failed: HRESULT 0x[0-9a-f]{8}(?: \([A-Z_]+\))?)$|)"
        R"(cannot (?:open a process's sound|set a process's sound up|start hearing a process's sound): HRESULT 0x[0-9a-f]{8}(?: \([A-Z_]+\))?$|)"
        R"(video (?:encoder|decoder): |game window duplication (?:paused|resumed)$)|)"
        R"(\[qml\] Spectate (?:game-video submission FPS |)"
        R"(game-video pending repaint spectate(?:ViewerSurface|ObsOutput)$|)"
        R"(marks: (?:accepted=\d+, limited=\d+, failed=\d+, skipped=\d+|)"
        R"(shown=\d+, discarded=\d+, layout=\d+, timing=\d+, mean relay-to-render ms=\d+)$|)"
        R"(laser (?:hold|toggle|off) (?:host|viewer) camera (?:true|false)$|)"
        R"(sharing toolbar collapsed (?:true|false)$)))"));
    static const QRegularExpression private_data(QStringLiteral(
        R"((?i)(?::[/\\]|\b(?:\d{1,3}\.){3}\d{1,3}\b|\b(?:[0-9a-f]{0,4}:){2,}[0-9a-f:]+\b))"));
    static const QRegularExpression peer_id(QStringLiteral(R"(\b[0-9a-f]{8,}\b)"));
    QStringList selected;
    for (auto line = lines.crbegin(); line != lines.crend() && selected.size() < kMaxLines;
         ++line) {
        QString entry = QString::fromUtf8(*line).trimmed();
        if (entry.size() > 600) continue;
        const auto match = diagnostic.match(entry);
        if (!match.hasMatch() || private_data.match(entry, match.capturedEnd(1)).hasMatch())
            continue;
        selected.prepend(entry.replace(peer_id, QStringLiteral("<peer>")));
    }
    return selected.join(u'\n');
}

bool CallController::copySpectateDiagnostics(const QString& version, bool hosting) {
    log_stats();
    const QString tail =
        spectate_diagnostic_tail(QDir(data_folder()).filePath(QStringLiteral("ratcast.log")));
    if (tail.isEmpty()) return false;
    const QString role = state_ == State::Idle ? QStringLiteral("未在房间")
                         : hosting             ? QStringLiteral("房主")
                                               : QStringLiteral("观众");
    copy(
        QStringLiteral("Bazaar Spectate %1 · %2\n复制时间 %3\n\n%4")
            .arg(version, role, QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs), tail));
    return true;
}

#ifdef Q_OS_WIN
namespace {

constexpr auto kSpectateDeliveryWindow = std::chrono::milliseconds(300);
// Older hosts may still send at a high refresh rate.
// A repaired frame can unblock 72 pictures at 240 Hz within that window.
constexpr size_t kSpectatePictureQueue = 96;

Result<std::unique_ptr<AudioSource>> open_spectate_game_sound(DWORD process, bool compatibility) {
    return open_audio_capture({.format = {48'000, 2},
                               .node = compatibility ? 0 : uint32_t(process),
                               .source = compatibility ? AudioCaptureSource::SystemSound
                                                       : AudioCaptureSource::Applications});
}

}  // namespace
#endif

void CallController::openSpectateRoom(const QString& link, bool host, bool managed) {
    if (state_ != State::Idle) return;
    const std::optional<RatsLink> url = parse_rats_link(link.trimmed().toStdString());
    if (!url) {
        set_notice(tr("That is not a link to a room."));
        return;
    }
    LOG_INFO("app", "opening room");
    CallConfig config = environment_.call;
    config.discoverable = false;
    config.managed_room = managed;
    config.dial = url->url;
    // The room's servers first: they are what its invites name on.
    config.servers = url->via;
    if (game_companion_) {
        bool dual_stack = false;
        if (config.servers.size() == 2) {
            const auto& v4 = config.servers[0];
            const auto& v6 = config.servers[1];
            const auto ip4 = librats::IpAddress::parse(v4.host);
            const auto ip6 = librats::IpAddress::parse(v6.host);
            dual_stack =
                managed && ip4 && ip4->is_v4() && ip6 && ip6->is_v6() && v4.port == v6.port;
        }
        if (config.servers.size() != 1 && !dual_stack) {
            set_notice(QStringLiteral("房间缺少唯一的媒体服务器。"));
            return;
        }
        config.dht = false;
        config.built_in_servers.clear();
        config.dht_seed_dir.clear();
        config.screen_direct_first = host;
        config.room_direct_endpoints = managed;
#ifdef Q_OS_WIN
        config.playback.picture_queue_frames = kSpectatePictureQueue;
#endif
    } else if (!meet_at_server(config)) {
        return;
    }
    start(std::move(config), host ? State::InRoom : State::Joining);
}

QString CallController::spectatePeerId() const {
    return call_ ? QString::fromStdString(call_->id().to_hex()) : QString{};
}

QString CallController::newSpectateClientKey() const {
    return QUuid::createUuid().toString(QUuid::Id128);
}

void CallController::setSpectatePeers(const QStringList& peers) {
    if (!call_) return;
    std::vector<PeerId> members;
    for (const QString& id : peers) {
        if (const auto member = PeerId::from_hex(id.toStdString())) members.push_back(*member);
    }
    call_->set_room_members(std::move(members));
    if (state_ == State::Joining) set_state(State::InRoom);
    update_members();
}

void CallController::shareGameWindow(const QString& window, int preferredLines,
                                     int preferredBitrateMbps) {
    if (state_ != State::InRoom || sharing_ || choosing_) return;
    game_capture_cropped_ = false;
#ifdef Q_OS_WIN
    bool valid = false;
    const auto hwnd = reinterpret_cast<HWND>(quintptr(window.toULongLong(&valid)));
    DWORD process = 0;
    if (valid && GetWindowThreadProcessId(hwnd, &process)) {
        const ScreenShareConfig config = spectate_game_share_config(
            preferredLines, spectate_share_frame_rate_, preferredBitrateMbps);
        const ScreenCaptureOptions capture{
            .monitors = false, .cursor = false, .gpu = true, .max_frame_rate = 60};
        auto source = wgc::capture_window(hwnd, capture);
        if (!source) {
            LOG_WARN("app", "game window WGC unavailable: " << to_string(source.error()));
            source = dxgi::duplicate_game_window(hwnd, capture);
            if (!source) {
                LOG_WARN("app", "game window DXGI unavailable: " << to_string(source.error()));
                set_notice(QStringLiteral(
                    "兼容采集无法启动。请让游戏完整显示在一个横向屏幕内，保持在前台且无遮挡。"));
                return;
            }
            game_capture_cropped_ = true;
            LOG_INFO("app", "game window capture using guarded DXGI viewport");
        } else {
            LOG_INFO("app", "game window capture using WGC");
        }
        (*source)->limit_frame_rate(config.video.frame_rate_num);
        share_opened(generation_, config, false,
                     ScreenShareSources{.pictures = std::move(*source)});
        if (sharing_) {
            active_spectate_frame_rate_ = int(config.video.frame_rate_num);
            active_spectate_lines_ = int(config.max_lines);
            active_spectate_bitrate_mbps_ = preferredBitrateMbps;
            spectate_quality_hint_ = {};
            game_process_ = process;
            game_record_window_ = quintptr(hwnd);
            LOG_INFO("app", "game share video limit "
                                << config.max_lines << "p " << config.video.frame_rate_num
                                << " FPS " << config.video.bitrate / 1'000'000.0 << " Mbit/s");
        }
        return;
    }
#endif
    set_notice(QStringLiteral("无法采集游戏窗口。"));
}

void CallController::changeSpectateShareFrameRate(int frame_rate) {
    if ((frame_rate != 30 && frame_rate != 60) || frame_rate == spectate_share_frame_rate_ ||
        spectate_frame_rate_pending_)
        return;
    if (!call_ || active_spectate_frame_rate_ == 0) {
        Q_EMIT spectateShareFrameRateApplied(frame_rate);
        return;
    }

    const auto profile = spectate_game_share_config(active_spectate_lines_, frame_rate,
                                                    active_spectate_bitrate_mbps_);
    const VideoCadence cadence{profile.video.frame_rate_num, profile.video.frame_rate_den,
                               profile.video.bitrate, profile.size_adaptation_bitrate,
                               profile.high_resolution_min_bitrate};
    const auto generation = generation_;
    const auto revision = spectate_share_revision_;
    const auto requested = call_->set_video_cadence(
        kScreenStream, cadence, [this, generation, revision, cadence](Result<void> outcome) {
            post(generation, [this, revision, cadence, outcome] {
                if (revision != spectate_share_revision_) return;
                spectate_frame_rate_pending_ = false;
                if (!outcome) {
                    set_notice(QStringLiteral("切换共享帧率失败，继续使用当前帧率。"));
                    return;
                }
                active_spectate_frame_rate_ = int(cadence.frame_rate_num);
                spectate_quality_hint_ = {};
                LOG_INFO("app", "game share switched to " << active_spectate_frame_rate_ << " FPS "
                                                          << cadence.max_bitrate / 1'000'000.0
                                                          << " Mbit/s");
                Q_EMIT spectateShareFrameRateApplied(active_spectate_frame_rate_);
            });
        });
    spectate_frame_rate_pending_ = bool(requested);
    if (!requested) set_notice(QStringLiteral("切换共享帧率失败，继续使用当前帧率。"));
}

bool CallController::gameSoundCompatibility() const {
#ifdef Q_OS_WIN
    static const bool legacy = [] {
        const auto version = QVersionNumber::fromString(QSysInfo::kernelVersion());
        return version.segmentCount() >= 3 && version.segmentAt(2) < 20348;
    }();
    return legacy;
#else
    return false;
#endif
}

void CallController::mute_room_playback_for_game_sound(bool muted) {
    game_sound_muted_playback_ = muted;
    if (voice_) voice_->set_deafened(deafened_ || muted);
}

void CallController::clear_game_sound() {
    mute_room_playback_for_game_sound(false);
    if (std::exchange(game_sound_, false)) Q_EMIT gameSoundChanged();
}

QString CallController::diagnoseGameSound(const QString& window) {
#ifdef Q_OS_WIN
    LOG_INFO("app", "game audio probe Windows " << QSysInfo::kernelVersion().toStdString());
    bool valid = false;
    const auto hwnd = reinterpret_cast<HWND>(quintptr(window.toULongLong(&valid)));
    DWORD process = 0;
    if (!valid || !GetWindowThreadProcessId(hwnd, &process) || process == 0) {
        LOG_WARN("app", "game audio probe invalid window");
        return QStringLiteral("找不到游戏窗口。");
    }
    const HANDLE game = OpenProcess(SYNCHRONIZE, FALSE, process);
    if (!game) {
        LOG_WARN("app", "game audio probe process access failed: " << GetLastError());
        return QStringLiteral("无法访问游戏进程，请复制日志。");
    }
    CloseHandle(game);
    if (game_sound_) {
        LOG_INFO("app", "game audio sharing started");
        return QStringLiteral("游戏声音正在共享。");
    }
    const bool compatibility = gameSoundCompatibility();
    if (compatibility) LOG_INFO("app", "game audio probe using default output loopback");
    auto sound = open_spectate_game_sound(process, compatibility);
    if (!sound) {
        LOG_WARN("app", "game audio probe open failed: " << to_string(sound.error()));
        return QStringLiteral("无法打开游戏音频采集，请复制日志。");
    }
    const auto started = (*sound)->start([](AudioFrame) {}, {});
    if (!started) {
        LOG_WARN("app", "game audio probe start failed: " << to_string(started.error()));
        return QStringLiteral("游戏音频采集初始化失败，请复制日志。");
    }
    (*sound)->stop();
    LOG_INFO("app", "game audio probe initialized");
    return compatibility ? QStringLiteral("兼容音频采集初始化成功，请复制日志。")
                         : QStringLiteral("游戏音频采集初始化成功，请复制日志查看结果。");
#else
    Q_UNUSED(window)
    return QStringLiteral("当前平台不支持此检测。");
#endif
}

void CallController::setGameSound(bool enabled) {
    if (!call_ || !sharing_ || !game_companion_ || enabled == game_sound_) return;
#ifdef Q_OS_WIN
    if (enabled) {
        if (game_process_ == 0) return;
        const auto fail_game_sound = [&](const QString& message) {
            LOG_WARN("app", message.toStdString());
            Q_EMIT gameSoundUnavailable(message);
        };
        const bool compatibility = gameSoundCompatibility();
        if (!compatibility) {
            // Process loopback includes descendants. A fallback launcher running
            // under the game must never feed the room's playback back into it.
            const HANDLE processes = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
            bool safe = false;
            if (processes != INVALID_HANDLE_VALUE) {
                PROCESSENTRY32W process{sizeof(PROCESSENTRY32W)};
                std::map<DWORD, DWORD> parents;
                if (Process32FirstW(processes, &process)) {
                    do {
                        parents.emplace(process.th32ProcessID, process.th32ParentProcessID);
                    } while (Process32NextW(processes, &process));
                    DWORD pid = GetCurrentProcessId();
                    for (size_t hops = 0; hops <= parents.size() && pid != game_process_; ++hops) {
                        const auto entry = parents.find(pid);
                        if (entry == parents.end() || entry->second == 0) {
                            safe = true;
                            break;
                        }
                        pid = entry->second;
                    }
                }
                CloseHandle(processes);
            }
            if (!safe) {
                LOG_WARN("app", "game audio sharing blocked by process isolation");
                fail_game_sound(QStringLiteral("无法隔离房间语音，已保持游戏声音关闭。"));
                return;
            }
        }
        auto sound = open_spectate_game_sound(game_process_, compatibility);
        if (!sound) {
            LOG_WARN("app", "game audio sharing open failed: " << to_string(sound.error()));
            fail_game_sound(QStringLiteral("此设备无法采集游戏声音。"));
            return;
        }
        ScreenShareConfig config;
        config.latency = kSpectateDeliveryWindow;
        if (compatibility) {
            mute_room_playback_for_game_sound(true);
            LOG_INFO("app", "game audio sharing using default output loopback");
        }
        const auto published = publish_screen_sound(*call_, std::move(*sound), config);
        if (!published) {
            mute_room_playback_for_game_sound(false);
            LOG_WARN("app", "game audio sharing publish failed: " << to_string(published.error()));
            fail_game_sound(QStringLiteral("此设备无法采集游戏声音。"));
            return;
        }
        LOG_INFO("app", "game audio sharing started");
    } else {
        call_->unpublish(kScreenSoundStream);
        clear_game_sound();
        return;
    }
    game_sound_ = true;
    Q_EMIT gameSoundChanged();
#endif
}

QVariantList CallController::embeddedMembers() const {
    QVariantList rows;
    for (const Member& member : members_.members()) {
        rows.push_back(QVariantMap{
            {"id", member.id},
            {"name", member.name.isEmpty() ? member.peer : member.name},
            {"muted", member.muted},
            {"speaking", member.speaking && !member.reconnecting},
            {"camera", member.camera && member.camera_shown},
            {"reconnecting", member.reconnecting},
            {"sharing", member.sharing},
        });
    }
    return rows;
}

QVariantList CallController::embeddedMessages() const {
    QVariantList rows;
    for (int row = std::max(0, chat_.rowCount() - 30); row < chat_.rowCount(); ++row) {
        const QModelIndex index = chat_.index(row);
        rows.push_back(QVariantMap{
            {"name", chat_.data(index, ChatModel::NameRole)},
            {"text", chat_.data(index, ChatModel::TextRole)},
            {"time", chat_.data(index, ChatModel::TimeRole)},
            {"key", chat_.data(index, ChatModel::KeyRole)},
            {"mine", chat_.data(index, ChatModel::MineRole)},
        });
    }
    return rows;
}

void CallController::roomChime() {
#ifdef Q_OS_WIN
    if (!game_sound_muted_playback_) MessageBeep(MB_OK);
#endif
}

double CallController::annotationClock() const {
    return double(std::chrono::duration_cast<std::chrono::milliseconds>(
                      SteadyClock::instance().now().time_since_epoch())
                      .count());
}

QString CallController::prepareTestUpdater() {
    const QDir companion(QCoreApplication::applicationDirPath());
    const QFileInfo updater(companion.filePath("../../../BazzarSpectateUpdater.exe"));
    QFile bundled(companion.filePath("../media/BazzarSpectateUpdater.exe"));
    if (bundled.exists()) {
        const auto refresh = [&] {
            if (!bundled.open(QIODevice::ReadOnly)) return false;
            const QByteArray bytes = bundled.readAll();
            if (bytes.isEmpty() || bundled.error() != QFileDevice::NoError) return false;
            QFile installed(updater.absoluteFilePath());
            if (installed.open(QIODevice::ReadOnly) && installed.readAll() == bytes) return true;
            installed.close();
            QSaveFile replacement(updater.absoluteFilePath());
            return replacement.open(QIODevice::WriteOnly) &&
                   replacement.write(bytes) == bytes.size() && replacement.commit();
        };
        if (!refresh()) {
            set_notice(QStringLiteral("更新器正在使用或无法写入，请稍后重试。"));
            return {};
        }
    }
    if (!updater.exists()) {
        set_notice(QStringLiteral("没有找到测试版更新器，请运行一次新版完整安装包。"));
        return {};
    }
    return updater.absoluteFilePath();
}

void CallController::checkTestUpdate() {
    const QString updater = prepareTestUpdater();
    if (updater.isEmpty()) {
        Q_EMIT testUpdateChecked(QStringLiteral("更新器无法启动，请检查安装后重试。"));
        return;
    }

    auto* process = new QProcess(this);
    auto* timeout = new QTimer(process);
    timeout->setSingleShot(true);
    connect(timeout, &QTimer::timeout, process, &QProcess::kill);
    QElapsedTimer clock;
    clock.start();
    connect(process, &QProcess::finished, this,
            [this, process, timeout, clock](int, QProcess::ExitStatus exit) {
                QString result;
                if (!timeout->isActive())
                    result = QStringLiteral("检查更新超时，请重试。");
                else if (exit == QProcess::NormalExit)
                    result = QString::fromUtf8(process->readAllStandardOutput()).trimmed();
                if (result.isEmpty()) result = QStringLiteral("更新器未返回检查结果，请重试。");
                timeout->stop();
                qInfo() << "Spectate update check" << clock.elapsed() << "ms";
                process->deleteLater();
                Q_EMIT testUpdateChecked(result);
            });
    connect(process, &QProcess::errorOccurred, this,
            [this, process, timeout](QProcess::ProcessError error) {
                if (error != QProcess::FailedToStart) return;
                timeout->stop();
                process->deleteLater();
                Q_EMIT testUpdateChecked(QStringLiteral("更新器无法启动，请稍后重试。"));
            });
    timeout->start(10000);
    process->setWorkingDirectory(QFileInfo(updater).absolutePath());
    process->start(updater, {QStringLiteral("--probe-from-game")});
}

bool CallController::launchTestUpdater() {
    const QString updater = prepareTestUpdater();
    return !updater.isEmpty() && QProcess::startDetached(updater, {QStringLiteral("--from-game")},
                                                         QFileInfo(updater).absolutePath());
}

bool CallController::launchSpectateUninstaller() {
    const QString updater = prepareTestUpdater();
    return !updater.isEmpty() &&
           QProcess::startDetached(updater, {QStringLiteral("--uninstall-from-game")},
                                   QFileInfo(updater).absolutePath());
}

QString CallController::testUpdateStatus(qint64 session_start) const {
    QFile status(QDir(QCoreApplication::applicationDirPath())
                     .filePath("../../../BazzarSpectate.update-status.txt"));
    if (!status.open(QIODevice::ReadOnly) ||
        status.fileTime(QFileDevice::FileModificationTime).toMSecsSinceEpoch() <= session_start)
        return {};
    return QString::fromUtf8(status.read(4096)).trimmed();
}

}  // namespace ratcast::app
