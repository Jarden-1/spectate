#include "spectate_window.h"

#include "game_channel.h"
#include "librats/util/logger.h"
#include "links.h"
#ifdef SPECTATE_LOCAL_CARD_ART
#include "card_art.h"
#endif

#include <QAbstractNativeEventFilter>
#include <QClipboard>
#include <QColor>
#include <QCursor>
#include <QDir>
#include <QFile>
#include <QFileSystemWatcher>
#include <QFont>
#include <QGuiApplication>
#include <QImage>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickItemGrabResult>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSvgRenderer>
#include <QTemporaryDir>
#include <QTimer>
#include <QVariant>

#include <windows.h>

#include <dwmapi.h>
#include <tlhelp32.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <ranges>
#include <utility>

namespace ratcast::app {
namespace {

// Front-to-back stacking order. Mounting policy belongs to each surface.
enum OverlayIndex : size_t {
    kToolbar,
    kSpeakerDock,
    kChat,
    kQuickChat,
    kCopyToast,
    kToolbarHint,
    kAnnotationOverlay,
    kViewerOverlay,
    kOverlayCount,
};

struct SpectateOverlay {
    QQuickWindow* window;
    const char* availability;
    bool game_child = false;
    HWND handle = nullptr;
};

using SpectateOverlays = std::array<SpectateOverlay, kOverlayCount>;

void place_room_overlays(QQuickWindow* room, HWND game, const SpectateOverlays& overlays,
                         const RECT& available, bool viewing) {
    const auto pixels = static_cast<qreal>(available.right - available.left);
    const LONG height = available.bottom - available.top;
    const bool hosting = room->property("hosting").toBool();
    const auto place = [&](const SpectateOverlay& surface, const auto& anchor) {
        RECT bounds{};
        if (!IsWindowVisible(surface.handle) || !GetWindowRect(surface.handle, &bounds)) return;
        const LONG width = bounds.right - bounds.left;
        const LONG window_height = bounds.bottom - bounds.top;
        const auto [x, y] = anchor(width, window_height);
        const LONG left =
            std::clamp(x, available.left, std::max(available.left, available.right - width));
        const LONG top =
            std::clamp(y, available.top, std::max(available.top, available.bottom - window_height));
        if (left != bounds.left || top != bounds.top) {
            POINT position{left, top};
            if (IsChild(game, surface.handle) && !ScreenToClient(game, &position)) return;
            SetWindowPos(surface.handle, nullptr, position.x, position.y, 0, 0,
                         SWP_NOZORDER | SWP_NOSIZE | SWP_NOACTIVATE);
        }
    };
    const auto center = [&](LONG width, LONG window_height) {
        return POINT{(available.right + available.left - width) / 2,
                     (available.bottom + available.top - window_height) / 2};
    };
    place(overlays[kToolbar], [&](LONG width, LONG window_height) {
        POINT point = center(width, window_height);
        if ((hosting || viewing) && !room->property("settingsOpen").toBool())
            point.y = available.top;
        return point;
    });
    const auto place_dock = [&](const SpectateOverlay& surface) {
        if (!surface.window) return;
        const auto point = surface.window->property("dockPoint").toPointF();
        place(surface, [&](LONG width, LONG window_height) {
            return POINT{
                available.left + std::lround(std::max(0.0, pixels - width) * point.x()),
                available.top + std::lround(std::max(0L, height - window_height) * point.y())};
        });
    };
    place_dock(overlays[kSpeakerDock]);
    place(overlays[kChat], center);
    place_dock(overlays[kQuickChat]);
    place(overlays[kCopyToast], [&](LONG width, LONG window_height) {
        POINT point = center(width, window_height);
        if (room->property("chatVisible").toBool()) point.y = available.top + height / 10;
        return point;
    });
    place(overlays[kToolbarHint], [&](LONG width, LONG window_height) {
        RECT toolbar{};
        if (!GetWindowRect(overlays[kToolbar].handle, &toolbar))
            return center(width, window_height);
        return POINT{toolbar.left +
                         std::lround(room->property("toolbarHintCenter").toReal() *
                                     room->devicePixelRatio()) -
                         width / 2,
                     toolbar.top +
                         std::lround(room->property("toolbarHintBottom").toReal() *
                                     room->devicePixelRatio()) +
                         4};
    });
}

class SpectateWindowFocus final : public QObject {
    Q_OBJECT

public:
    explicit SpectateWindowFocus(HWND game) : game_(game) {}

    Q_INVOKABLE bool hasStreamingApp() const {
        DWORD session = 0;
        if (!ProcessIdToSessionId(GetCurrentProcessId(), &session)) return false;
        const auto snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snapshot == INVALID_HANDLE_VALUE) return false;
        PROCESSENTRY32W entry{};
        entry.dwSize = sizeof(entry);
        bool found = false;
        for (BOOL next = Process32FirstW(snapshot, &entry); next && !found;
             next = Process32NextW(snapshot, &entry)) {
            const auto name = QString::fromWCharArray(entry.szExeFile);
            if (name.compare(QStringLiteral("obs64.exe"), Qt::CaseInsensitive) != 0 &&
                name.compare(QStringLiteral("obs32.exe"), Qt::CaseInsensitive) != 0 &&
                name != QStringLiteral("直播伴侣.exe"))
                continue;
            DWORD process_session = 0;
            found = ProcessIdToSessionId(entry.th32ProcessID, &process_session) &&
                    process_session == session;
        }
        CloseHandle(snapshot);
        return found;
    }

    Q_INVOKABLE void activate(QWindow* window) const {
        if (!window || !window->isVisible()) return;
        const auto handle = reinterpret_cast<HWND>(window->winId());
        if (!IsChild(game_, handle)) {
            window->requestActivate();
            return;
        }
        if (GetForegroundWindow() != game_ && !SetForegroundWindow(game_)) return;
        SetFocus(handle);
    }

    void game() const {
        if (GetForegroundWindow() != game_) SetForegroundWindow(game_);
        if (GetForegroundWindow() == game_) SetFocus(game_);
    }

private:
    HWND game_;
};

class PracticeViewer final : public QObject {
    Q_OBJECT

public:
    PracticeViewer(QString game_window, QString api)
        : game_window_(std::move(game_window)), api_(std::move(api)) {
        for (auto& seat : seats_) {
            connect(&seat.process, &QProcess::started, this, [&seat] {
                AllowSetForegroundWindow(static_cast<DWORD>(seat.process.processId()));
            });
            connect(&seat.process, &QProcess::errorOccurred, this,
                    [this, &seat](QProcess::ProcessError error) {
                        if (error == QProcess::FailedToStart) {
                            seat.channel.reset();
                            Q_EMIT failed();
                        }
                    });
            connect(&seat.process, &QProcess::finished, this,
                    [this, &seat](int code, QProcess::ExitStatus status) {
                        seat.channel.reset();
                        if (status == QProcess::NormalExit && code != EXIT_SUCCESS) Q_EMIT failed();
                    });
        }
    }

    Q_INVOKABLE void start(const QString& code, int slot) {
        static const QRegularExpression valid_code(
            QStringLiteral("\\A[23456789ABCDEFGHJKLMNPQRSTUVWXYZ]{8}\\z"));
        if (slot < 1 || slot > int(seats_.size()) || !valid_code.match(code).hasMatch()) return;
        auto& seat = seats_[size_t(slot - 1)];
        if (seat.process.state() != QProcess::NotRunning) {
            if (seat.room == code) {
                AllowSetForegroundWindow(static_cast<DWORD>(seat.process.processId()));
                command(seat, "practiceShow");
            }
            return;
        }
        seat.channel = std::make_unique<QTemporaryDir>(
            QDir::temp().filePath("BazzarSpectate-practice-XXXXXX"));
        if (!seat.channel->isValid()) {
            seat.channel.reset();
            Q_EMIT failed();
            return;
        }
        seat.room = code;
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("SPECTATE_ROOM_API"), api_);
        seat.process.setProcessEnvironment(environment);
        seat.process.start(
            QCoreApplication::applicationFilePath(),
            {QStringLiteral("--profile"),
             QStringLiteral("practice-viewer-") + QString::number(slot),
             QStringLiteral("--game-window"), game_window_, QStringLiteral("--practice-room"), code,
             QStringLiteral("--practice-channel"), QFileInfo(seat.channel->path()).fileName(),
             QStringLiteral("--practice-slot"), QString::number(slot)});
    }

    Q_INVOKABLE void stop() {
        for (auto& seat : seats_) {
            if (seat.process.state() == QProcess::NotRunning) continue;
            command(seat, "practiceStop");
            const QString channel = seat.channel ? seat.channel->path() : QString{};
            QTimer::singleShot(5500, this, [&seat, channel] {
                if (seat.channel && seat.channel->path() == channel &&
                    seat.process.state() != QProcess::NotRunning)
                    seat.process.kill();
            });
        }
    }

    Q_INVOKABLE void focusGame() const {
        const auto handle = reinterpret_cast<HWND>(quintptr(game_window_.toULongLong()));
        if (IsWindow(handle)) SetForegroundWindow(handle);
    }

    bool ownsProcess(DWORD pid) const {
        return pid && std::ranges::any_of(seats_, [pid](const Seat& seat) {
                   return seat.process.processId() == pid;
               });
    }

Q_SIGNALS:
    void failed();

private:
    struct Seat {
        std::unique_ptr<QTemporaryDir> channel;
        QString room;
        QProcess process;
        quint64 command = 0;
    };
    static void command(Seat& seat, const QByteArray& action) {
        if (!seat.channel) return;
        QSaveFile file(
            QDir(seat.channel->path())
                .filePath(QStringLiteral("command-%1.json").arg(++seat.command, 10, 10, u'0')));
        if (!file.open(QIODevice::WriteOnly)) return;
        const auto payload =
            QJsonDocument(QJsonObject{{QStringLiteral("action"), QString::fromLatin1(action)},
                                      {QStringLiteral("value"), QString()}})
                .toJson(QJsonDocument::Compact);
        if (file.write(payload) == payload.size()) file.commit();
    }

    std::array<Seat, 3> seats_;
    QString game_window_, api_;
};

class SpectatePointer final : public QAbstractNativeEventFilter {
public:
    explicit SpectatePointer(const SpectateOverlays& overlays) : overlays_(overlays) {}

    ~SpectatePointer() override {
        if (game_cursor_) DestroyCursor(game_cursor_);
        if (fallback_) DestroyCursor(fallback_);
    }

    void observeGameCursor();
    void loadLocalCursor(const QString& path);

    bool nativeEventFilter(const QByteArray& type, void* message, qintptr* result) override {
        if (type != "windows_generic_MSG") return false;
        const auto& event = *static_cast<MSG*>(message);
        auto* room = overlays_[kToolbar].window;
        const bool binding = room->property("laserCaptureArmed").toBool();
        if (!binding) {
            binding_down_.clear();
            binding_peak_.clear();
        } else if (event.hwnd == overlays_[kToolbar].handle) {
            const bool pressed = event.message == WM_KEYDOWN || event.message == WM_SYSKEYDOWN;
            const bool released = event.message == WM_KEYUP || event.message == WM_SYSKEYUP;
            const auto key = static_cast<int>(event.wParam);
            if (pressed || released) {
                if (key == VK_ESCAPE && pressed)
                    QMetaObject::invokeMethod(room, "cancelLaser", Qt::QueuedConnection);
                if (bindableKey(key)) {
                    if (pressed && !binding_down_.contains(key)) binding_down_.push_back(key);
                    if (released) binding_down_.removeAll(key);
                    if (binding_down_.size() > binding_peak_.size()) binding_peak_ = binding_down_;
                    if (binding_down_.isEmpty() && !binding_peak_.isEmpty()) {
                        QStringList keys;
                        for (const auto& virtual_key : binding_peak_)
                            keys.push_back(virtual_key.toString());
                        QTimer::singleShot(0, room, [room, keys] {
                            room->setProperty("laserCaptureResult", keys.join(u'+'));
                        });
                        binding_peak_.clear();
                    }
                }
                if (result) *result = 0;
                return true;
            }
        }
        if (event.hwnd == overlays_[kAnnotationOverlay].handle && event.message == WM_NCHITTEST) {
            const POINT point{static_cast<short>(LOWORD(event.lParam)),
                              static_cast<short>(HIWORD(event.lParam))};
            // The annotation can temporarily own keyboard focus. Leave the room controls
            // above the game reachable even if activation changes the native stacking order.
            for (size_t i = 0; i < 4; ++i) {
                RECT bounds{};
                const auto handle = overlays_[i].handle;
                if (IsWindowVisible(handle) && GetWindowRect(handle, &bounds) &&
                    PtInRect(&bounds, point)) {
                    *result = HTTRANSPARENT;
                    return true;
                }
            }
        }
        if (event.message == WM_MOUSEACTIVATE) {
            const bool sharing = event.hwnd == overlays_[kToolbar].handle &&
                                 room->property("hosting").toBool() &&
                                 !room->property("settingsOpen").toBool();
            const bool drawing = (event.hwnd == overlays_[kViewerOverlay].handle ||
                                  event.hwnd == overlays_[kAnnotationOverlay].handle) &&
                                 room->property("laserActive").toBool();
            // Neither drawing surface needs keyboard focus to receive the stroke.
            if (sharing || drawing || event.hwnd == overlays_[kSpeakerDock].handle) {
                *result = MA_NOACTIVATE;
                return true;
            }
        }
        if (event.message != WM_SETCURSOR || LOWORD(event.lParam) != HTCLIENT) return false;
        if ((event.hwnd == overlays_[kAnnotationOverlay].handle ||
             event.hwnd == overlays_[kViewerOverlay].handle) &&
            room->property("laserActive").toBool()) {
            SetCursor(nullptr);
            *result = TRUE;
            return true;
        }
        for (const auto& surface : overlays_) {
            if (surface.handle != event.hwnd || !surface.window) continue;
            const auto shape = surface.window->cursor().shape();
            const bool video = event.hwnd == overlays_[kViewerOverlay].handle;
            if (shape != Qt::ArrowCursor && !(video && shape == Qt::BlankCursor)) continue;
            // The video can inherit a blank cursor before Qt dispatches its first hover.
            // Give the ordinary pointer a visible fallback and leave text and drag shapes to Qt.
            prepareFallback(surface.window->devicePixelRatio());
            HCURSOR arrow = local_cursor_.isNull() && game_cursor_ ? game_cursor_ : fallback_;
            if (!arrow) arrow = LoadCursorW(nullptr, IDC_ARROW);
            SetCursor(arrow);
            *result = TRUE;
            return true;
        }
        return false;
    }

private:
    static bool bindableKey(int key) {
        return key == VK_CONTROL || key == VK_SHIFT || key == VK_MENU || key == VK_BACK ||
               key == VK_TAB || key == VK_RETURN || (key >= VK_SPACE && key <= VK_DOWN) ||
               key == VK_INSERT || key == VK_DELETE || (key >= '0' && key <= '9') ||
               (key >= 'A' && key <= 'Z') || (key >= VK_NUMPAD0 && key <= VK_F24) ||
               (key >= VK_OEM_1 && key <= VK_OEM_3) || (key >= VK_OEM_4 && key <= VK_OEM_7);
    }

    void prepareFallback(qreal scale);

    const SpectateOverlays& overlays_;
    QVariantList binding_down_, binding_peak_;
    HCURSOR game_cursor_ = nullptr;
    HCURSOR invisible_game_cursor_ = nullptr;
    HCURSOR fallback_ = nullptr;
    QImage local_cursor_;
    qreal fallback_scale_ = 0;
};

void SpectatePointer::loadLocalCursor(const QString& path) {
    if (!local_cursor_.isNull()) return;
    QImageReader reader(path, "png");
    const QSize size = reader.size();
    if (!size.isValid() || size.width() > 256 || size.height() > 256) return;
    const auto pixels = reader.read().convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < pixels.height(); ++y) {
        const auto* row = reinterpret_cast<const QRgb*>(pixels.constScanLine(y));
        if (std::any_of(row, row + pixels.width(),
                        [](QRgb pixel) { return qAlpha(pixel) >= 128; })) {
            local_cursor_ = pixels;
            fallback_scale_ = 0;
            break;
        }
    }
}

void SpectatePointer::prepareFallback(qreal scale) {
    if (fallback_ && fallback_scale_ == scale) return;
    const int extent = qRound(28 * scale);
    QImage pixels;
    QPoint hotspot;
    if (!local_cursor_.isNull()) {
        pixels =
            local_cursor_.scaled(extent, extent, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        // The tip is in the upper left; use the first visible pixel from that corner.
        int distance = pixels.width() + pixels.height();
        for (int y = 0; y < pixels.height(); ++y)
            for (int x = 0; x < pixels.width() && x + y < distance; ++x)
                if (qAlpha(pixels.pixel(x, y)) >= 128) {
                    hotspot = {x, y};
                    distance = x + y;
                }
    } else {
        pixels = QImage(extent, extent, QImage::Format_ARGB32_Premultiplied);
        pixels.fill(Qt::transparent);
        QPainter painter(&pixels);
        painter.scale(scale, scale);
        painter.setRenderHint(QPainter::Antialiasing);
        QPainterPath arrow;
        arrow.moveTo(3, 3);
        arrow.lineTo(23, 12);
        arrow.lineTo(15, 13.5);
        arrow.lineTo(11, 11.5);
        arrow.lineTo(11, 20);
        arrow.lineTo(7, 23);
        arrow.closeSubpath();
        QLinearGradient ivory(3, 3, 14, 22);
        ivory.setColorAt(0, QColor("#fffbed"));
        ivory.setColorAt(1, QColor("#e4c17f"));
        painter.setBrush(ivory);
        painter.setPen(QPen(QColor("#a76b27"), 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawPath(arrow);
        hotspot = {qRound(3 * scale), qRound(3 * scale)};
    }
    const auto source = pixels.toHICON();
    if (!source) return;
    ICONINFO icon{};
    const bool copied = GetIconInfo(source, &icon);
    DestroyIcon(source);
    if (!copied) return;
    icon.fIcon = FALSE;
    icon.xHotspot = hotspot.x();
    icon.yHotspot = hotspot.y();
    const auto replacement = CreateIconIndirect(&icon);
    if (icon.hbmColor) DeleteObject(icon.hbmColor);
    if (icon.hbmMask) DeleteObject(icon.hbmMask);
    if (!replacement) return;
    if (fallback_) DestroyCursor(fallback_);
    fallback_ = replacement;
    fallback_scale_ = scale;
}

void SpectatePointer::observeGameCursor() {
    // The game may draw its own cursor in the frame or expose a native cursor.
    if (game_cursor_) return;
    CURSORINFO info{sizeof(CURSORINFO)};
    if (!GetCursorInfo(&info) || !(info.flags & CURSOR_SHOWING) || !info.hCursor ||
        info.hCursor == fallback_ || info.hCursor == invisible_game_cursor_)
        return;
    static const auto system_cursors = [] {
        const std::array ids{IDC_ARROW,    IDC_IBEAM,    IDC_WAIT,        IDC_CROSS,  IDC_UPARROW,
                             IDC_SIZENWSE, IDC_SIZENESW, IDC_SIZEWE,      IDC_SIZENS, IDC_SIZEALL,
                             IDC_NO,       IDC_HAND,     IDC_APPSTARTING, IDC_HELP};
        std::array<HCURSOR, ids.size()> cursors{};
        std::ranges::transform(ids, cursors.begin(),
                               [](auto id) { return LoadCursorW(nullptr, id); });
        return cursors;
    }();
    if (std::ranges::find(system_cursors, info.hCursor) != system_cursors.end()) return;
    const auto pixels = QImage::fromHICON(info.hCursor).convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < pixels.height(); ++y) {
        const auto* row = reinterpret_cast<const QRgb*>(pixels.constScanLine(y));
        if (std::any_of(row, row + pixels.width(), [](QRgb pixel) { return qAlpha(pixel) != 0; })) {
            game_cursor_ = CopyCursor(info.hCursor);
            if (game_cursor_) LOG_INFO("app", "Spectate using the native game pointer");
            return;
        }
    }
    invisible_game_cursor_ = info.hCursor;
}

}  // namespace

int run_spectate_window(QGuiApplication& app, QQmlApplicationEngine& engine, LinkOpener& links,
                        const SpectateWindowOptions& options) {
    const auto& [game_window, game_session, practice_room, practice_channel, practice_slot] =
        options;
    QFont game_font = QGuiApplication::font();
    game_font.setFamilies({QStringLiteral("Microsoft YaHei UI"), QStringLiteral("Segoe UI")});
    QGuiApplication::setFont(game_font);
    bool numeric = false;
    const auto game = reinterpret_cast<HWND>(quintptr(game_window.toULongLong(&numeric)));
    DWORD game_pid = 0;
    if (!numeric || !GetWindowThreadProcessId(game, &game_pid)) return EXIT_FAILURE;
    const bool embedded = !game_session.isEmpty();
    const QString channel_path = QDir(QDir::tempPath()).filePath("BazzarSpectate-" + game_session);
    const QString practice_path = QDir::temp().filePath(practice_channel);
    if (embedded &&
        (!QRegularExpression(QStringLiteral("\\A[a-f0-9]{32}\\z")).match(game_session).hasMatch() ||
         !QDir(channel_path).exists()))
        return EXIT_FAILURE;
    if (embedded) app.setQuitOnLastWindowClosed(false);
    if (!practice_room.isEmpty() && !QDir(practice_path).exists()) return EXIT_FAILURE;
    engine.rootContext()->setContextProperty(QStringLiteral("gameChannel"),
                                             embedded ? new GameChannel(channel_path, &engine)
                                             : !practice_room.isEmpty()
                                                 ? new GameChannel(practice_path, &engine)
                                                 : nullptr);
    QFile version(QDir(QCoreApplication::applicationDirPath()).filePath("../test-version.txt"));
    const QString test_version = version.open(QIODevice::ReadOnly)
                                     ? QString::fromUtf8(version.readLine()).trimmed()
                                     : QStringLiteral("本地测试版");
    const QString room_api =
        qEnvironmentVariable("SPECTATE_ROOM_API", "https://api.zhanghaoyang.cn/spectate");
    QVariantMap card_art;
    GameChannel* native_art_channel = nullptr;
#ifdef SPECTATE_LOCAL_CARD_ART
    const auto native_art_path = qEnvironmentVariable("SPECTATE_NATIVE_CARD_ART");
    if (!native_art_path.isEmpty()) native_art_channel = new GameChannel(native_art_path, &engine);
    const QString local_app_data = qEnvironmentVariable("LOCALAPPDATA");
    if (!local_app_data.isEmpty())
        card_art = register_local_card_art(
            engine,
            QDir(local_app_data).filePath(QStringLiteral("BazaarPlusPlusInstaller/card-catalog")));
    const auto fallback_card_art = card_art;
    if (!native_art_path.isEmpty()) card_art.insert(native_card_art(native_art_path));
#endif
    engine.rootContext()->setContextProperty(QStringLiteral("gameArtChannel"), native_art_channel);
    PracticeViewer practice_viewer(game_window, room_api);
    SpectateWindowFocus window_focus(game);
    // A virtual viewer watches the game from the same desktop. Its own playback
    // cannot be put in the window that serves as its source.
    const bool practice = !practice_room.isEmpty();
    std::unique_ptr<QWindow> game_parent(practice ? nullptr : QWindow::fromWinId(WId(game)));
    if (!practice && !game_parent) return EXIT_FAILURE;
    engine.setInitialProperties({
        {QStringLiteral("gameWindow"), game_window},
        {QStringLiteral("embeddedKey"), game_session},
        {QStringLiteral("testVersion"), test_version},
        {QStringLiteral("companionPid"), QCoreApplication::applicationPid()},
        {QStringLiteral("roomApi"), room_api},
        {QStringLiteral("cardArt"), card_art},
        {QStringLiteral("practiceRoom"), practice_room},
        {QStringLiteral("practiceSlot"), practice_slot},
        {QStringLiteral("practiceViewer"), QVariant::fromValue<QObject*>(&practice_viewer)},
        {QStringLiteral("nativeWindowFocus"), QVariant::fromValue<QObject*>(&window_focus)},
    });
    engine.loadFromModule("Ratcast", "SpectateRoom");
    if (engine.rootObjects().isEmpty()) return EXIT_FAILURE;
    auto* room = qobject_cast<QQuickWindow*>(engine.rootObjects().constFirst());
#ifdef SPECTATE_LOCAL_CARD_ART
    QFileSystemWatcher native_art_watcher;
    if (!native_art_path.isEmpty()) {
        native_art_watcher.addPath(native_art_path);
        const auto refresh_card_art = [room, &card_art, &fallback_card_art, &native_art_path] {
            auto next = fallback_card_art;
            next.insert(native_card_art(native_art_path));
            if (card_art == next) return;
            card_art = std::move(next);
            room->setProperty("cardArt", card_art);
        };
        QObject::connect(&native_art_watcher, &QFileSystemWatcher::directoryChanged, room,
                         refresh_card_art);
        refresh_card_art();
    }
#endif
    if (!room) return EXIT_FAILURE;
    const auto mount = [room, game, practice](SpectateOverlay& surface, QWindow* parent) {
        const auto window = surface.window;
        bool available = false;
        if (window) {
            if (!practice) {
                if (parent) window->setParent(parent);
                // QML otherwise waits for the foreign wrapper's Qt visibility.
                window->setTransientParent(nullptr);
            }
            const auto handle = reinterpret_cast<HWND>(window->winId());
            if (parent) {
                available = IsChild(game, handle) != FALSE;
            } else if (IsWindow(handle) && !IsChild(game, handle)) {
                SetWindowLongPtrW(handle, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(game));
                available = GetWindow(handle, GW_OWNER) == game;
                if (available && practice)
                    available = SetWindowDisplayAffinity(handle, WDA_EXCLUDEFROMCAPTURE) != FALSE;
            }
            surface.handle = available ? handle : nullptr;
        }
        room->setProperty(surface.availability, available);
        const auto kind = parent ? "game child" : practice ? "excluded practice" : "local room";
        LOG_INFO("app", kind << " surface " << surface.availability << '=' << available);
    };
    const auto find = [room](const char* name) {
        return room->findChild<QQuickWindow*>(QString::fromLatin1(name));
    };
    SpectateOverlays overlays{{
        {room, "overlayAvailable"},
        {find("spectateSpeakerDock"), "speakerAvailable"},
        {find("spectateChat"), "chatAvailable"},
        {find("spectateQuickChat"), "quickChatAvailable"},
        {find("spectateCopyToast"), "toastAvailable"},
        {find("spectateToolbarHint"), "toolbarHintAvailable"},
        {find("spectateAnnotation"), "annotationAvailable"},
        {find("spectateViewerSurface"), "viewerAvailable", true},
    }};
    // Keep room controls in desktop recordings and out of captures of the game window.
    // Set the native window kind once, so room transitions never replace render surfaces.
    for (auto& surface : overlays) mount(surface, surface.game_child ? game_parent.get() : nullptr);
    if (practice && (!overlays[kToolbar].handle || !overlays[kViewerOverlay].handle))
        return EXIT_FAILURE;
    SpectatePointer pointer(overlays);
#ifdef SPECTATE_LOCAL_CARD_ART
    if (!native_art_path.isEmpty()) {
        const auto path = QDir(native_art_path).filePath(QStringLiteral("game-cursor.png"));
        pointer.loadLocalCursor(path);
        QObject::connect(&native_art_watcher, &QFileSystemWatcher::directoryChanged,
                         &native_art_watcher, [&pointer, path] { pointer.loadLocalCursor(path); });
    }
#endif
    qApp->installNativeEventFilter(&pointer);
    BOOL animations = TRUE;
    if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0))
        room->setProperty("motionEnabled", animations != FALSE);
    links.show_to(room);
    QTimer follow;
    follow.setTimerType(Qt::PreciseTimer);
    QTimer place_after_resize;
    place_after_resize.setSingleShot(true);
    bool placement_dirty = true;
    bool viewer_repaint_pending = false;
    auto synchronize = [room, game, game_pid, overlays, practice, &window_focus, &placement_dirty,
                        &viewer_repaint_pending, &pointer, &practice_viewer, closing = false,
                        revision = -1, previous_game = RECT{}, previous_capture = RECT{},
                        annotation_excluded = false, topmost = false, capture_revision = 0,
                        previous_foreground = HWND{}, previous_focus = HWND{},
                        last_focus = std::chrono::steady_clock::time_point{},
                        previous_cursor = POINT{}, key_held = false, escape_held = false,
                        pointer_states = std::array<bool, kOverlayCount>{},
                        visible_layers = std::array<bool, kOverlayCount>{}]() mutable {
        DWORD owner_pid = 0;
        if (!GetWindowThreadProcessId(game, &owner_pid) || owner_pid != game_pid) {
            if (!std::exchange(closing, true)) {
                room->close();
                QTimer::singleShot(5600, qApp, &QCoreApplication::quit);
            }
            return;
        }
        const HWND focused = GetForegroundWindow();
        const HWND keyboard = practice ? focused : GetFocus();
        DWORD focused_pid = 0;
        if (focused) GetWindowThreadProcessId(focused, &focused_pid);
        const bool minimized = IsIconic(game);
        const bool focused_practice = practice_viewer.ownsProcess(focused_pid);
        const DWORD companion_pid = GetCurrentProcessId();
        bool foreground = !minimized && !focused_practice &&
                          (focused_pid == game_pid || focused_pid == companion_pid);
        for (HWND owner = focused; owner && !foreground && !minimized && !focused_practice;
             owner = GetWindow(owner, GW_OWNER)) {
            if (owner == game ||
                std::ranges::any_of(overlays, [owner](const SpectateOverlay& surface) {
                    return owner == surface.handle;
                })) {
                foreground = true;
                break;
            }
        }
        const auto now = std::chrono::steady_clock::now();
        if (foreground) last_focus = now;
        // A focus handoff may briefly leave no foreground window. Keep the viewer
        // intact through that gap, without accepting keyboard input outside the game.
        const bool on_top =
            foreground || (!minimized && !focused && room->property("watching").toBool() &&
                           now - last_focus < std::chrono::milliseconds(180));
        const bool foreground_changed = std::exchange(previous_foreground, focused) != focused;
        const bool keyboard_changed = std::exchange(previous_focus, keyboard) != keyboard;
        const bool focus_changed = foreground_changed || keyboard_changed;
        if (focus_changed && foreground) placement_dirty = true;
        if (std::exchange(topmost, on_top) != on_top) {
            room->setProperty("gameFocused", on_top);
            if (practice) {
                for (const auto& surface : std::views::reverse(overlays))
                    if (surface.handle)
                        SetWindowPos(surface.handle, on_top ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0,
                                     0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            }
        }
        const auto down = [](int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; };
        const bool binding = foreground && room->property("laserCaptureArmed").toBool();
        const bool escape = foreground && down(VK_ESCAPE);
        if (std::exchange(escape_held, escape) != escape && escape)
            QMetaObject::invokeMethod(room, "cancelLaser");
        const auto chord_down = [&](const QVariantList& keys) {
            return foreground && !binding && !escape && !keys.isEmpty() && !down(VK_LWIN) &&
                   !down(VK_RWIN) &&
                   std::ranges::all_of(keys,
                                       [&](const QVariant& key) { return down(key.toInt()); }) &&
                   std::ranges::none_of(
                       std::array{VK_CONTROL, VK_SHIFT, VK_MENU},
                       [&](int modifier) { return down(modifier) && !keys.contains(modifier); });
        };
        const bool holding = chord_down(room->property("laserKeyCodes").toList());
        if (std::exchange(key_held, holding) != holding)
            QMetaObject::invokeMethod(room, holding ? "beginLaserHold" : "endLaserHold");
        const bool inspect = !room->property("laserActive").toBool() &&
                             room->property("viewerVisible").toBool() &&
                             chord_down(room->property("enchantKeyCodes").toList());
        if (room->property("inspectEnchants").toBool() != inspect)
            room->setProperty("inspectEnchants", inspect);
        RECT game_rect{};
        POINT cursor{};
        const bool have_cursor = GetCursorPos(&cursor);
        const HWND hit = have_cursor ? WindowFromPoint(cursor) : nullptr;
        const HWND under_cursor = practice ? GetAncestor(hit, GA_ROOT) : hit;
        if (on_top && under_cursor == game) pointer.observeGameCursor();
        constexpr std::array watched_surfaces{
            std::pair{kToolbar, "toolbarPointerInside"},
            std::pair{kSpeakerDock, "speakerPointerInside"},
            std::pair{kQuickChat, "quickPointerInside"},
        };
        for (const auto& [surface, property] : watched_surfaces) {
            const HWND handle = overlays[surface].handle;
            RECT bounds{};
            const bool inside = foreground && have_cursor && IsWindowVisible(handle) &&
                                GetWindowRect(handle, &bounds) && PtInRect(&bounds, cursor) &&
                                (under_cursor == handle || under_cursor == game ||
                                 under_cursor == overlays[kViewerOverlay].handle ||
                                 under_cursor == overlays[kAnnotationOverlay].handle);
            if (std::exchange(pointer_states[surface], inside) != inside)
                room->setProperty(property, inside);
        }
        if (have_cursor && (cursor.x != previous_cursor.x || cursor.y != previous_cursor.y)) {
            previous_cursor = cursor;
            // Any pointer motion hands the toolbar back from the keyboard shortcut
            // to hover, including motion that first enters the expanded toolbar.
            if (room->property("toolbarKeyboard").toBool())
                room->setProperty("toolbarKeyboard", false);
            if (!pointer_states[kSpeakerDock] && overlays[kSpeakerDock].window)
                overlays[kSpeakerDock].window->setProperty("keyboardInUse", false);
        }
        const int capture = room->property("panelCaptureRevision").toInt();
        if (std::exchange(capture_revision, capture) != capture && on_top) {
            const auto surface =
                std::ranges::find_if(overlays, [under_cursor](const SpectateOverlay& entry) {
                    return entry.handle && entry.handle == under_cursor;
                });
            if (surface != overlays.end() && surface->window->isVisible()) {
                const auto snapshot = surface->window->contentItem()->grabToImage();
                if (snapshot)
                    QObject::connect(
                        snapshot.get(), &QQuickItemGrabResult::ready, room,
                        [room, snapshot] {
                            if (snapshot->image().isNull()) return;
                            QGuiApplication::clipboard()->setImage(snapshot->image());
                            QMetaObject::invokeMethod(room, "panelCopied");
                        },
                        Qt::SingleShotConnection);
            }
        }
        if (minimized || !GetClientRect(game, &game_rect)) return;
        POINT origin{};
        if (!ClientToScreen(game, &origin)) return;
        OffsetRect(&game_rect, origin.x, origin.y);
        RECT captured{};
        const bool cropped = room->property("gameCaptureCropped").toBool();
        if (cropped ||
            FAILED(DwmGetWindowAttribute(game, DWMWA_EXTENDED_FRAME_BOUNDS, &captured,
                                         sizeof captured)) ||
            IsRectEmpty(&captured) || captured.left > game_rect.left ||
            captured.top > game_rect.top || captured.right < game_rect.right ||
            captured.bottom < game_rect.bottom)
            captured = game_rect;
        const LONG capture_width = captured.right - captured.left;
        const LONG capture_height = captured.bottom - captured.top;
        if (capture_width <= 0 || capture_height <= 0) return;
        const auto fit_surface = [game](HWND handle, const RECT& target) {
            RECT bounds{};
            if (GetWindowRect(handle, &bounds) && EqualRect(&bounds, &target)) return;
            POINT position{target.left, target.top};
            if (IsChild(game, handle) && !ScreenToClient(game, &position)) return;
            SetWindowPos(handle, nullptr, position.x, position.y, target.right - target.left,
                         target.bottom - target.top,
                         SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOOWNERZORDER);
        };
        const auto annotation = overlays[kAnnotationOverlay].handle;
        if (annotation && (placement_dirty || !EqualRect(&previous_capture, &captured) ||
                           room->property("laserActive").toBool()))
            fit_surface(annotation, captured);
        if (annotation) {
            if (!practice && std::exchange(annotation_excluded, cropped) != cropped &&
                !SetWindowDisplayAffinity(annotation,
                                          cropped ? WDA_EXCLUDEFROMCAPTURE : WDA_NONE)) {
                LOG_WARN("app", "could not change annotation capture affinity: " << GetLastError());
            }
            const auto style = GetWindowLongPtrW(annotation, GWL_EXSTYLE);
            const bool drawing =
                foreground && IsWindowVisible(annotation) && room->property("laserActive").toBool();
            const auto next_style =
                drawing ? style & ~LONG_PTR(WS_EX_TRANSPARENT) : style | WS_EX_TRANSPARENT;
            if (style != next_style) {
                SetWindowLongPtrW(annotation, GWL_EXSTYLE, next_style);
                SetWindowPos(
                    annotation, nullptr, 0, 0, 0, 0,
                    SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
            }
            const HWND current_hit = drawing && style != next_style && have_cursor
                                         ? WindowFromPoint(cursor)
                                         : under_cursor;
            const bool over_picture = drawing && have_cursor &&
                                      (current_hit == game || current_hit == annotation) &&
                                      PtInRect(&captured, cursor);
            const auto point = over_picture
                                   ? QPointF(double(cursor.x - captured.left) / capture_width,
                                             double(cursor.y - captured.top) / capture_height)
                                   : QPointF(-1, -1);
            if (room->property("gamePointer").toPointF() != point)
                room->setProperty("gamePointer", point);
        } else if (room->property("gamePointer").toPointF() != QPointF(-1, -1)) {
            room->setProperty("gamePointer", QPointF(-1, -1));
        }
        const int next = room->property("placementRevision").toInt();
        if (!std::exchange(placement_dirty, false) && next == revision &&
            EqualRect(&previous_game, &game_rect) && EqualRect(&previous_capture, &captured))
            return;
        previous_game = game_rect;
        previous_capture = captured;
        room->setProperty("captureClient",
                          QRectF(double(game_rect.left - captured.left) / capture_width,
                                 double(game_rect.top - captured.top) / capture_height,
                                 double(game_rect.right - game_rect.left) / capture_width,
                                 double(game_rect.bottom - game_rect.top) / capture_height));
        revision = next;
        auto visible = visible_layers;
        for (size_t index = 0; index < visible.size(); ++index) {
            const HWND handle = overlays[index].handle;
            visible[index] = IsWindowVisible(handle);
            // Qt refreshes the owner from transientParent when showing a top-level window.
            if (visible[index] && !practice && !overlays[index].game_child &&
                GetWindow(handle, GW_OWNER) != game)
                SetWindowLongPtrW(handle, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(game));
        }
        const bool layer_visibility_changed = std::exchange(visible_layers, visible) != visible;
        MONITORINFO monitor{sizeof(MONITORINFO)};
        RECT available = game_rect;
        const auto viewer = overlays[kViewerOverlay].handle;
        const bool viewing = visible[kViewerOverlay];
        if (GetMonitorInfoW(MonitorFromWindow(game, MONITOR_DEFAULTTONEAREST), &monitor)) {
            if (viewing && practice) {
                available = monitor.rcMonitor;
            } else {
                RECT visible_game{};
                IntersectRect(&visible_game, &game_rect, &monitor.rcMonitor);
                const bool fills_monitor = EqualRect(&visible_game, &monitor.rcMonitor);
                IntersectRect(&available, &game_rect,
                              fills_monitor ? &monitor.rcMonitor : &monitor.rcWork);
            }
        }
        if (IsRectEmpty(&available)) return;
        const auto pixels = static_cast<qreal>(available.right - available.left);
        const int game_width =
            std::max(1, static_cast<int>(pixels / room->devicePixelRatio()) - 16);
        if (room->property("gameWidth").toInt() != game_width)
            room->setProperty("gameWidth", game_width);
        const LONG height = available.bottom - available.top;
        const QSizeF area(pixels / room->devicePixelRatio(), height / room->devicePixelRatio());
        if (room->property("placementArea").toSizeF() != area)
            room->setProperty("placementArea", area);
        if (viewing) fit_surface(viewer, available);
        // Win32 activation can raise the full-screen viewer without changing visibility.
        // Restore the controls above it whenever focus changes within the overlay.
        if (on_top && (layer_visibility_changed || focus_changed)) {
            for (size_t index = visible.size(); index-- > 0;) {
                if (!visible[index]) continue;
                const bool owned = practice || !overlays[index].game_child;
                SetWindowPos(overlays[index].handle, owned ? HWND_TOPMOST : HWND_TOP, 0, 0, 0, 0,
                             SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOMOVE | SWP_NOSIZE);
            }
        }
        place_room_overlays(room, game, overlays, available, viewing);
        // Showing the embedded child at the same bounds can leave Qt without a paint event.
        if (viewing && (viewer_repaint_pending || (foreground_changed && foreground)) &&
            IsChild(game, viewer)) {
            viewer_repaint_pending = false;
            InvalidateRect(viewer, nullptr, FALSE);
        }
    };
    QObject::connect(&follow, &QTimer::timeout, room, [&] { synchronize(); });
    QObject::connect(&place_after_resize, &QTimer::timeout, room, [&] { synchronize(); });
    QObject::connect(room, SIGNAL(placementRevisionChanged()), &place_after_resize, SLOT(start()),
                     Qt::QueuedConnection);
    const auto schedule_placement = [&] {
        placement_dirty = true;
        if (!place_after_resize.isActive()) place_after_resize.start(0);
    };
    if (const auto* viewer_window = overlays[kViewerOverlay].window; viewer_window && !practice) {
        viewer_repaint_pending = viewer_window->isVisible();
        QObject::connect(
            viewer_window, &QWindow::visibleChanged, &place_after_resize,
            [&viewer_repaint_pending](bool visible) { viewer_repaint_pending = visible; });
    }
    for (const auto& surface : overlays) {
        if (!surface.window) continue;
        QObject::connect(surface.window, &QWindow::widthChanged, &place_after_resize,
                         schedule_placement);
        QObject::connect(surface.window, &QWindow::heightChanged, &place_after_resize,
                         schedule_placement);
        QObject::connect(surface.window, &QWindow::visibleChanged, &place_after_resize,
                         schedule_placement);
    }
    follow.start(16);
    const int result = QGuiApplication::exec();
    qApp->removeNativeEventFilter(&pointer);
    if (game_parent) {
        for (const auto& surface : overlays) {
            if (!surface.window || surface.window->parent() != game_parent.get()) continue;
            surface.window->hide();
            surface.window->setParent(nullptr);
        }
    }
    if (embedded) QDir(channel_path).removeRecursively();
    return result;
}

}  // namespace ratcast::app

#include "spectate_window.moc"
