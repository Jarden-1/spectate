#include "call_controller.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSaveFile>
#include <QUuid>

#include <algorithm>
#include <chrono>
#include <map>
#include <utility>

#include "librats/util/logger.h"
#ifdef Q_OS_WIN
#include <tlhelp32.h>
#include "../../engine/src/windows/graphics_capture.h"
#endif

namespace ratcast::app {

#ifdef Q_OS_WIN
namespace {

constexpr auto kSpectateDeliveryWindow = std::chrono::milliseconds(300);

uint32_t display_refresh_rate(HWND window) {
    MONITORINFOEXW monitor{};
    monitor.cbSize = sizeof monitor;
    DEVMODEW mode{};
    mode.dmSize = sizeof mode;
    if (GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST),
                        reinterpret_cast<MONITORINFO*>(&monitor)) &&
        EnumDisplaySettingsW(monitor.szDevice, ENUM_CURRENT_SETTINGS, &mode) &&
        (mode.dmFields & DM_DISPLAYFREQUENCY) && mode.dmDisplayFrequency > 1)
        return mode.dmDisplayFrequency;
    return 60;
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
        if (config.servers.size() != 1) {
            set_notice(QStringLiteral("房间缺少唯一的媒体服务器。"));
            return;
        }
        config.dht = false;
        config.built_in_servers.clear();
        config.dht_seed_dir.clear();
        config.screen_via_server = host;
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

void CallController::shareGameWindow(const QString& window) {
    if (state_ != State::InRoom || sharing_ || choosing_) return;
#ifdef Q_OS_WIN
    bool valid = false;
    const auto hwnd = reinterpret_cast<HWND>(quintptr(window.toULongLong(&valid)));
    DWORD process = 0;
    if (valid && GetWindowThreadProcessId(hwnd, &process)) {
        ScreenShareConfig config;
        config.window = true;
        config.sound = false;
        config.max_lines = 1080;
        // Keep the 1080-line stream and its bitrate ceiling stable at high refresh rates.
        config.adapt_size = false;
        config.bitrate_by_size = false;
        // Allow another repair round on a relayed connection before a frame expires.
        config.latency = kSpectateDeliveryWindow;
        config.video.frame_rate_num = display_refresh_rate(hwnd);
        auto source =
            wgc::capture_window(hwnd, {.monitors = false, .gpu = true, .max_frame_rate = 0});
        if (source) {
            share_opened(generation_, config, false,
                         ScreenShareSources{.pictures = std::move(*source)});
            if (sharing_) {
                game_process_ = process;
                game_record_window_ = quintptr(hwnd);
                setGameSound(true);
            }
            return;
        }
    }
#endif
    set_notice(QStringLiteral("无法采集游戏窗口。"));
}

void CallController::setGameSound(bool enabled) {
    if (!call_ || !sharing_ || !game_companion_ || enabled == game_sound_) return;
#ifdef Q_OS_WIN
    if (enabled) {
        if (game_process_ == 0) return;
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
            set_notice(QStringLiteral("无法隔离房间语音，已保持游戏声音关闭。"));
            return;
        }
        auto sound = open_audio_capture({.format = {48'000, 2},
                                         .node = uint32_t(game_process_),
                                         .source = AudioCaptureSource::Applications});
        ScreenShareConfig config;
        config.latency = kSpectateDeliveryWindow;
        if (!sound || !publish_screen_sound(*call_, std::move(*sound), config)) {
            set_notice(QStringLiteral("此设备无法采集游戏声音。"));
            return;
        }
    } else {
        call_->unpublish(kScreenSoundStream);
    }
    game_sound_ = enabled;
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
    MessageBeep(MB_OK);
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

QString CallController::testUpdateStatus(qint64 session_start) const {
    QFile status(QDir(QCoreApplication::applicationDirPath())
                     .filePath("../../../BazzarSpectate.update-status.txt"));
    if (!status.open(QIODevice::ReadOnly) ||
        status.fileTime(QFileDevice::FileModificationTime).toMSecsSinceEpoch() <= session_start)
        return {};
    return QString::fromUtf8(status.read(4096)).trimmed();
}

}  // namespace ratcast::app
