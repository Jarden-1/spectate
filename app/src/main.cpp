#include "call_controller.h"
#ifdef SPECTATE_LOCAL_CARD_ART
#include "card_art.h"
#endif
#include "game_channel.h"
#include "install.h"
#include "language.h"
#include "librats/util/logger.h"
#include "links.h"
#include "ratcast/client/log_file.h"
#include "ratcast/version.h"
#include "system_log.h"

#include <QtQml/qqmlextensionplugin.h>
#include <QAbstractNativeEventFilter>
#include <QColor>
#include <QClipboard>
#include <QCommandLineParser>
#include <QCursor>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileSystemWatcher>
#include <QFont>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickItemGrabResult>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QString>
#include <QSvgRenderer>
#include <QSysInfo>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <QVariant>
#ifdef Q_OS_WIN
#include <windows.h>
#include <dwmapi.h>
#endif

#ifdef Q_OS_ANDROID
#include <QJniEnvironment>
#include <QJniObject>
#include <QStyleHints>

#include "ratcast/engine/android.h"
#endif

#include <algorithm>
#include <ranges>
#include <array>
#include <cmath>
#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <cstring>

// Our QML modules, linked in statically.
Q_IMPORT_QML_PLUGIN(Ratcast_VideoPlugin)
Q_IMPORT_QML_PLUGIN(Ratcast_CallPlugin)
Q_IMPORT_QML_PLUGIN(Ratcast_UpdatePlugin)
Q_IMPORT_QML_PLUGIN(Ratcast_LanguagePlugin)

namespace {

#ifdef Q_OS_WIN
struct SpectateOverlay {
    QQuickWindow* window;
    HWND handle;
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
            connect(&seat.process, &QProcess::errorOccurred, this, [this, &seat](QProcess::ProcessError error) {
                if (error == QProcess::FailedToStart) {
                    seat.channel.reset();
                    Q_EMIT failed();
                }
            });
            connect(&seat.process, &QProcess::finished, this, [this, &seat](int code, QProcess::ExitStatus status) {
                seat.channel.reset();
                if (status == QProcess::NormalExit && code != EXIT_SUCCESS) Q_EMIT failed();
            });
        }
    }

    Q_INVOKABLE void start(const QString& code, int slot) {
        static const QRegularExpression valid_code(QStringLiteral("\\A[23456789ABCDEFGHJKLMNPQRSTUVWXYZ]{8}\\z"));
        if (slot < 1 || slot > int(seats_.size()) || !valid_code.match(code).hasMatch()) return;
        auto& seat = seats_[size_t(slot - 1)];
        if (seat.process.state() != QProcess::NotRunning) {
            if (seat.room == code) {
                AllowSetForegroundWindow(static_cast<DWORD>(seat.process.processId()));
                command(seat, "practiceShow");
            }
            return;
        }
        seat.channel = std::make_unique<QTemporaryDir>(QDir::temp().filePath("BazzarSpectate-practice-XXXXXX"));
        if (!seat.channel->isValid()) {
            seat.channel.reset();
            Q_EMIT failed();
            return;
        }
        seat.room = code;
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("SPECTATE_ROOM_API"), api_);
        seat.process.setProcessEnvironment(environment);
        seat.process.start(QCoreApplication::applicationFilePath(),
            {QStringLiteral("--profile"), QStringLiteral("practice-viewer-") + QString::number(slot),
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
                if (seat.channel && seat.channel->path() == channel && seat.process.state() != QProcess::NotRunning)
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
        QSaveFile file(QDir(seat.channel->path()).filePath(
            QStringLiteral("command-%1.json").arg(++seat.command, 10, 10, u'0')));
        if (!file.open(QIODevice::WriteOnly)) return;
        file.write("{\"action\":\"" + action + "\"}");
        file.commit();
    }

    std::array<Seat, 3> seats_;
    QString game_window_, api_;
};

class SpectatePointer final : public QAbstractNativeEventFilter {
public:
    explicit SpectatePointer(const std::array<SpectateOverlay, 7>& overlays)
        : overlays_(overlays) {}

    ~SpectatePointer() override {
        if (game_cursor_) DestroyCursor(game_cursor_);
        if (fallback_) DestroyCursor(fallback_);
    }

    void observeGameCursor();

    bool nativeEventFilter(const QByteArray& type, void* message, qintptr* result) override {
        if (type != "windows_generic_MSG") return false;
        const auto& event = *static_cast<MSG*>(message);
        auto* room = overlays_[0].window;
        const bool binding = room->property("laserCaptureArmed").toBool();
        if (!binding) {
            binding_down_.clear();
            binding_peak_.clear();
        } else if (event.hwnd == overlays_[0].handle) {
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
                        for (const auto& virtual_key : binding_peak_) keys.push_back(virtual_key.toString());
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
        if (event.hwnd == overlays_[6].handle && event.message == WM_NCHITTEST) {
            const POINT point{static_cast<short>(LOWORD(event.lParam)), static_cast<short>(HIWORD(event.lParam))};
            // The annotation can temporarily own keyboard focus. Leave the room controls
            // above the game reachable even if activation changes the native stacking order.
            for (size_t i = 0; i < 4; ++i) {
                RECT bounds{};
                const auto handle = overlays_[i].handle;
                if (IsWindowVisible(handle) && GetWindowRect(handle, &bounds) && PtInRect(&bounds, point)) {
                    *result = HTTRANSPARENT;
                    return true;
                }
            }
        }
        if (event.message == WM_MOUSEACTIVATE) {
            const bool sharing = event.hwnd == overlays_[0].handle &&
                room->property("hosting").toBool() && !room->property("settingsOpen").toBool();
            if (sharing || event.hwnd == overlays_[1].handle) {
                *result = MA_NOACTIVATE;
                return true;
            }
        }
        if (event.message != WM_SETCURSOR || LOWORD(event.lParam) != HTCLIENT) return false;
        if ((event.hwnd == overlays_[6].handle && room->property("laserActive").toBool()) ||
            (event.hwnd == overlays_[0].handle && room->property("viewerPointerInside").toBool())) {
            SetCursor(nullptr);
            *result = TRUE;
            return true;
        }
        for (const auto& surface : overlays_) {
            if (surface.handle != event.hwnd || !surface.window ||
                surface.window->cursor().shape() != Qt::ArrowCursor) continue;
            // Set the client arrow here so the platform cannot substitute the Windows arrow.
            // Qt Quick still handles its text and drag cursors.
            if (!game_cursor_) prepareFallback(surface.window->devicePixelRatio());
            if (const auto arrow = game_cursor_ ? game_cursor_ : fallback_) {
                SetCursor(arrow);
                *result = TRUE;
                return true;
            }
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

    const std::array<SpectateOverlay, 7>& overlays_;
    QVariantList binding_down_, binding_peak_;
    HCURSOR game_cursor_ = nullptr;
    HCURSOR invisible_game_cursor_ = nullptr;
    HCURSOR fallback_ = nullptr;
    qreal fallback_scale_ = 0;
};

void SpectatePointer::prepareFallback(qreal scale) {
    if (fallback_ && fallback_scale_ == scale) return;
    QImage pixels(qRound(28 * scale), qRound(28 * scale), QImage::Format_ARGB32_Premultiplied);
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
    painter.end();
    const auto source = pixels.toHICON();
    if (!source) return;
    ICONINFO icon{};
    const bool copied = GetIconInfo(source, &icon);
    DestroyIcon(source);
    if (!copied) return;
    icon.fIcon = FALSE;
    icon.xHotspot = icon.yHotspot = qRound(3 * scale);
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
    if (!GetCursorInfo(&info) || !(info.flags & CURSOR_SHOWING) ||
        !info.hCursor || info.hCursor == fallback_ || info.hCursor == invisible_game_cursor_) return;
    static const auto system_cursors = [] {
        const std::array ids{IDC_ARROW, IDC_IBEAM, IDC_WAIT, IDC_CROSS, IDC_UPARROW,
            IDC_SIZENWSE, IDC_SIZENESW, IDC_SIZEWE, IDC_SIZENS, IDC_SIZEALL, IDC_NO, IDC_HAND,
            IDC_APPSTARTING, IDC_HELP};
        std::array<HCURSOR, ids.size()> cursors{};
        std::ranges::transform(ids, cursors.begin(), [](auto id) { return LoadCursorW(nullptr, id); });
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
#endif

/// Qt's messages, QML's warnings among them, logged with the rest: in the log
/// file too.
void log_qt_message(QtMsgType type, const QMessageLogContext& context, const QString& text) {
    using librats::LogLevel;
    LogLevel level = LogLevel::ERROR;  // critical and fatal
    switch (type) {
        case QtDebugMsg: level = LogLevel::DEBUG; break;
        case QtInfoMsg: level = LogLevel::INFO; break;
        case QtWarningMsg: level = LogLevel::WARN; break;
        default: break;
    }
    const bool named = context.category && std::strcmp(context.category, "default") != 0;
    librats::Logger::getInstance().log(level, named ? context.category : "qt", text.toStdString());
}

/// What the window asks of Android's activity; elsewhere nothing. Its
/// toBackground(): the app sent behind as Home sends it (a window cannot be
/// minimized there), the room going on. Its share full screen (or a camera's
/// wider than high): turned on its side, either way up, as a film is watched;
/// back as it was after.
class Activity final : public QObject {
    Q_OBJECT

public:
    explicit Activity(QObject* window) : window_(window) {}

public Q_SLOTS:
    void to_background() {
#ifdef Q_OS_ANDROID
        QJniObject activity = QNativeInterface::QAndroidApplication::context();
        if (activity.isValid()) activity.callMethod<jboolean>("moveTaskToBack", jboolean(true));
#endif
    }

    void on_its_side_changed() {
#ifdef Q_OS_ANDROID
        // ActivityInfo's SCREEN_ORIENTATION_SENSOR_LANDSCAPE, _UNSPECIFIED.
        const jint orientation = window_->property("onItsSide").toBool() ? 6 : -1;
        QJniObject activity = QNativeInterface::QAndroidApplication::context();
        if (activity.isValid()) activity.callMethod<void>("setRequestedOrientation", orientation);
#endif
    }

private:
    QObject* window_;
};

/// Tells the window Qt quits (its `quitting`) before Qt closes it, for its
/// closing to go along rather than keep the room on — in the tray, or behind
/// as Back sends it: Qt quits only once every window has closed. Android's
/// activity gone (the app swiped out of the recent ones while a room keeps
/// the process) quits so, its thread waiting for main() to end; the window
/// kept, the app's screen stays blank until it is killed.
class QuitTeller final : public QObject {
public:
    explicit QuitTeller(QObject* window) : window_(window) {}

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::Quit) window_->setProperty("quitting", true);
        return QObject::eventFilter(watched, event);
    }

private:
    QObject* window_;
};

}  // namespace

int main(int argc, char* argv[]) {
    // What Qt itself makes of "import QtQuick.Controls" — every ToolTip —
    // drawn in the style of the rest of the window.
    if (!qEnvironmentVariableIsSet("QT_QUICK_CONTROLS_STYLE"))
        qputenv("QT_QUICK_CONTROLS_STYLE", "Material");
    QGuiApplication app(argc, argv);
#ifdef Q_OS_ANDROID
    // What the engine reaches only through Java (the screen kept on).
    ratcast::android::attach(QJniEnvironment::javaVM(),
                             QNativeInterface::QAndroidApplication::context().object());
    // The window is dark whatever the system's mode, and so the system bars'
    // icons are light over it: Qt would follow a light system's, dark.
    QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Dark);
#endif
    ratcast::app::LinkOpener links;
    // Qt takes the user's locale on Unix; numbers written and read below Qt —
    // the call's stats, codecs' options — keep the C one, as Qt advises.
    std::setlocale(LC_NUMERIC, "C");
    QGuiApplication::setApplicationName(QStringLiteral("Bazzar spectate"));
    QGuiApplication::setOrganizationName(QStringLiteral("Bazzar spectate"));
    QGuiApplication::setApplicationVersion(QString::fromLatin1(ratcast::version()));
    // Wayland finds the window's icon by its desktop entry; Windows' is the
    // executable's own (ratcast.rc.in), macOS's Dock the bundle's (ratcast.icns).
    QGuiApplication::setDesktopFileName(QStringLiteral("ratcast"));
#ifndef Q_OS_WIN
    QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/ratcast/ratcast.png")));
#endif
    // Links in rich text (the chat's) are drawn in the palette's colour as
    // they are read: one the dark window shows.
    QPalette palette = QGuiApplication::palette();
    palette.setColor(QPalette::Link, QColor(0x81, 0xd4, 0xfa));  // Material Light Blue 200
    QGuiApplication::setPalette(palette);
    // The buttons' icons are SVG, drawn by Qt SVG's image plugin. Used here,
    // the library is linked for real (a linker drops one nothing uses), and so
    // each deploy tool — windeployqt, macdeployqt, androiddeployqt, linuxdeploy
    // — brings it and its plugin along.
    static_cast<void>(QSvgRenderer::staticMetaObject.className());

    QCommandLineParser options;
    options.setApplicationDescription(
        QStringLiteral("Rooms to talk, share a screen and watch one in."));
    options.addHelpOption();
    options.addVersionOption();
    const QCommandLineOption stats(
        QStringLiteral("stats"),
        QStringLiteral("In a call, print how it goes on standard output every two seconds."));
    const QCommandLineOption stats_every(
        QStringLiteral("stats-every"),
        QStringLiteral("In a call, print how it goes every <seconds> instead."),
        QStringLiteral("seconds"));
    const QCommandLineOption profile_option(
        QStringLiteral("profile"), QStringLiteral("Use a separate local profile for testing."),
        QStringLiteral("name"));
    const QCommandLineOption game_window_option(QStringLiteral("game-window"),
        QStringLiteral("Open the game companion for a window."), QStringLiteral("handle"));
    const QCommandLineOption game_session_option(QStringLiteral("game-session"),
        QStringLiteral("An in-game session channel."), QStringLiteral("key"));
    const QCommandLineOption practice_room_option(QStringLiteral("practice-room"),
        QStringLiteral("Join a room using an isolated local spectator profile."), QStringLiteral("code"));
    const QCommandLineOption practice_channel_option(QStringLiteral("practice-channel"),
        QStringLiteral("The local control channel for a practice viewer."), QStringLiteral("name"));
    const QCommandLineOption practice_slot_option(QStringLiteral("practice-slot"),
        QStringLiteral("The local profile number of a practice viewer."), QStringLiteral("number"));
    options.addOptions({stats, stats_every, profile_option, game_window_option, game_session_option,
                        practice_room_option, practice_channel_option, practice_slot_option});
    options.addPositionalArgument(QStringLiteral("link"),
                                  QStringLiteral("A link to a room, to join at once."),
                                  QStringLiteral("[link]"));
    options.process(app);
    const QString link = options.positionalArguments().value(0);
    const QString game_window = options.value(game_window_option);
    const QString game_session = options.value(game_session_option);
    const bool separate_profile = options.isSet(profile_option);
    const QString practice_room = options.value(practice_room_option);
    const QString practice_channel = options.value(practice_channel_option);
    const int practice_slot = options.value(practice_slot_option).toInt();
    if (!practice_room.isEmpty()) {
        const QRegularExpression valid_channel(QStringLiteral("\\ABazzarSpectate-practice-[A-Za-z0-9]{6}\\z"));
        if (!separate_profile || game_window.isEmpty() || !game_session.isEmpty() ||
            practice_slot < 1 || practice_slot > 3 || !valid_channel.match(practice_channel).hasMatch())
            return EXIT_FAILURE;
    }
    if (separate_profile) {
        const QString profile = options.value(profile_option);
        const QRegularExpression valid_name(QStringLiteral("\\A[a-z0-9][a-z0-9-]{0,31}\\z"));
        if (!valid_name.match(profile).hasMatch()) {
            std::fputs("Bazzar spectate: invalid --profile name\n", stderr);
            return EXIT_FAILURE;
        }
        QGuiApplication::setApplicationName(QStringLiteral("Bazzar spectate-") + profile);
    }

    // One app to a data folder: started beside it, this process hands it the
    // link and ends, before touching what that one is using — the update, the
    // log, the files of the folder.
    const QString data = ratcast::app::data_folder();
    ratcast::app::SingleInstance instance(data);
    if (instance.handed_over(link)) return EXIT_SUCCESS;

    // An update an earlier run downloaded, put in place before anything else
    // is loaded: the new version then starts in this one's place.
    if (!separate_profile && ratcast::app::update::start_updated()) return EXIT_SUCCESS;

    // From here this is the app; a start while the window is made waits for
    // it. As it quits the name is let go, for an update's restart.
    instance.listen(&links);
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &instance,
                     &ratcast::app::SingleInstance::stop);

    ratcast::app::forget_rooms_nodes(data);
    const ratcast::LogFile log(
        {.path = QDir(data).filePath(QStringLiteral("ratcast.log")).toStdString()});
    qInstallMessageHandler(log_qt_message);
    LOG_INFO("app", "ratcast " << ratcast::version() << ", librats " << ratcast::librats_version()
                               << ", Qt " << qVersion() << ", "
                               << QSysInfo::prettyProductName().toStdString() << " "
                               << QSysInfo::currentCpuArchitecture().toStdString());
    // The times logged are this computer's own: told against UTC, so that two
    // members' logs line up.
    const int offset = QDateTime::currentDateTime().offsetFromUtc() / 60;
    LOG_INFO("app",
             "times are UTC" << QString::asprintf("%c%02d:%02d", offset < 0 ? '-' : '+',
                                                  std::abs(offset) / 60, std::abs(offset) % 60)
                                    .toStdString());
    ratcast::app::log_system();

    if (!separate_profile) ratcast::app::register_link_scheme();
    int every = options.isSet(stats) ? 2 : 0;
    if (options.isSet(stats_every)) {
        bool number = false;
        every = options.value(stats_every).toInt(&number);
        if (!number || every <= 0) {
            std::fputs("ratcast: --stats-every wants a number of seconds\n", stderr);
            return EXIT_FAILURE;
        }
    }

    QQmlApplicationEngine engine;
    // The language kept, or the system's: in place before the window is made.
    ratcast::app::Language language(&engine);
    LOG_INFO("app", "language " << language.current().toStdString()
                                << (language.chosen().isEmpty() ? ", the system's" : ", chosen"));
    if (!game_window.isEmpty()) {
#ifdef Q_OS_WIN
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
        if (embedded && (!QRegularExpression(QStringLiteral("\\A[a-f0-9]{32}\\z"))
                               .match(game_session).hasMatch() || !QDir(channel_path).exists()))
            return EXIT_FAILURE;
        if (embedded) app.setQuitOnLastWindowClosed(false);
        if (!practice_room.isEmpty() && !QDir(practice_path).exists()) return EXIT_FAILURE;
        engine.rootContext()->setContextProperty(QStringLiteral("gameChannel"), embedded
            ? new GameChannel(channel_path, &engine)
            : !practice_room.isEmpty() ? new GameChannel(practice_path, &engine) : nullptr);
        QFile version(QDir(QCoreApplication::applicationDirPath()).filePath("../test-version.txt"));
        const QString test_version = version.open(QIODevice::ReadOnly)
            ? QString::fromUtf8(version.readLine()).trimmed() : QStringLiteral("本地测试版");
        const QString room_api = qEnvironmentVariable("SPECTATE_ROOM_API",
            "https://api.zhanghaoyang.cn/spectate");
        QVariantMap card_art;
        GameChannel* native_art_channel = nullptr;
#ifdef SPECTATE_LOCAL_CARD_ART
        const auto native_art_path = qEnvironmentVariable("SPECTATE_NATIVE_CARD_ART");
        if (!native_art_path.isEmpty()) native_art_channel = new GameChannel(native_art_path, &engine);
        const QString local_app_data = qEnvironmentVariable("LOCALAPPDATA");
        if (!local_app_data.isEmpty())
            card_art = register_local_card_art(engine,
                QDir(local_app_data).filePath(QStringLiteral("BazaarPlusPlusInstaller/card-catalog")));
        const auto fallback_card_art = card_art;
        if (!native_art_path.isEmpty()) card_art.insert(native_card_art(native_art_path));
#endif
        engine.rootContext()->setContextProperty(QStringLiteral("gameArtChannel"), native_art_channel);
        PracticeViewer practice_viewer(game_window, room_api);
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
            QObject::connect(&native_art_watcher, &QFileSystemWatcher::directoryChanged, room, refresh_card_art);
            refresh_card_art();
        }
#endif
        if (!room) return EXIT_FAILURE;
        const auto protect = [game, room](QQuickWindow* window, const char* property) -> SpectateOverlay {
            const auto handle = window ? reinterpret_cast<HWND>(window->winId()) : nullptr;
            bool filtered = false;
            if (IsWindow(handle)) {
                SetWindowLongPtrW(handle, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(game));
                filtered = SetWindowDisplayAffinity(handle, WDA_EXCLUDEFROMCAPTURE) != FALSE;
            }
            room->setProperty(property, filtered);
            LOG_INFO("app", "game controls capture exclusion " << property << '=' << filtered);
            return {window, handle};
        };
        const auto find = [room](const char* name) {
            return room->findChild<QQuickWindow*>(QString::fromLatin1(name));
        };
        const std::array overlays{
            protect(room, "overlayProtected"),
            protect(find("spectateSpeakerDock"), "speakerProtected"),
            protect(find("spectateChat"), "chatProtected"),
            protect(find("spectateQuickChat"), "quickChatProtected"),
            protect(find("spectateCopyToast"), "toastProtected"),
            protect(find("spectateToolbarHint"), "toolbarHintProtected"),
            protect(find("spectateAnnotation"), "annotationProtected"),
        };
        if (!practice_room.isEmpty() && !room->property("overlayProtected").toBool())
            return EXIT_FAILURE;
        SpectatePointer pointer(overlays);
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
        auto synchronize = [room, game, game_pid, overlays, &placement_dirty, &pointer, &practice_viewer, closing = false,
                            revision = -1, previous_game = RECT{}, previous_capture = RECT{}, topmost = false,
                            capture_revision = 0, previous_cursor = POINT{}, laser_state = false,
                            key_held = false, escape_held = false,
                            pointer_states = std::array<bool, 3>{}]() mutable {
            DWORD owner_pid = 0;
            if (!GetWindowThreadProcessId(game, &owner_pid) || owner_pid != game_pid) {
                if (!std::exchange(closing, true)) {
                    room->close();
                    QTimer::singleShot(5600, qApp, &QCoreApplication::quit);
                }
                return;
            }
            const HWND focused = GetForegroundWindow();
            DWORD focused_pid = 0;
            if (focused) GetWindowThreadProcessId(focused, &focused_pid);
            const bool minimized = IsIconic(game);
            bool on_top = false;
            const bool focused_practice = practice_viewer.ownsProcess(focused_pid);
            for (HWND owner = focused; owner && !minimized && !focused_practice; owner = GetWindow(owner, GW_OWNER)) {
                if (owner == game || std::ranges::any_of(overlays, [owner](const SpectateOverlay& surface) {
                    return owner == surface.handle;
                })) {
                    on_top = true;
                    break;
                }
            }
            if (std::exchange(topmost, on_top) != on_top) {
                room->setProperty("gameFocused", on_top);
                for (const auto& surface : std::views::reverse(overlays))
                    if (surface.handle)
                        SetWindowPos(surface.handle, on_top ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            }
            const auto down = [](int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; };
            const bool binding = on_top && room->property("laserCaptureArmed").toBool();
            const bool escape = on_top && down(VK_ESCAPE);
            if (std::exchange(escape_held, escape) != escape && escape)
                QMetaObject::invokeMethod(room, "cancelLaser");
            const auto chord_down = [&](const QVariantList& keys) {
                return on_top && !binding && !escape && !keys.isEmpty() && !down(VK_LWIN) && !down(VK_RWIN) &&
                    std::ranges::all_of(keys, [&](const QVariant& key) { return down(key.toInt()); }) &&
                    std::ranges::none_of(std::array{VK_CONTROL, VK_SHIFT, VK_MENU}, [&](int modifier) {
                        return down(modifier) && !keys.contains(modifier);
                    });
            };
            const bool holding = chord_down(room->property("laserKeyCodes").toList());
            if (std::exchange(key_held, holding) != holding) {
                if (!holding && focused == overlays[6].handle && room->property("laserHold").toBool())
                    SetForegroundWindow(game);
                QMetaObject::invokeMethod(room, holding ? "beginLaserHold" : "endLaserHold");
            }
            const bool inspect = !room->property("laserActive").toBool() && room->property("viewerVisible").toBool() &&
                chord_down(room->property("enchantKeyCodes").toList());
            if (room->property("inspectEnchants").toBool() != inspect) room->setProperty("inspectEnchants", inspect);
            RECT game_rect{};
            POINT cursor{};
            const bool have_cursor = GetCursorPos(&cursor);
            const auto under_cursor = have_cursor ? GetAncestor(WindowFromPoint(cursor), GA_ROOT) : nullptr;
            if (on_top && under_cursor == game) pointer.observeGameCursor();
            constexpr std::array watched_surfaces{0, 1, 3};
            constexpr std::array pointer_properties{"toolbarPointerInside", "speakerPointerInside", "quickPointerInside"};
            for (size_t i = 0; i < watched_surfaces.size(); ++i) {
                const HWND handle = overlays[watched_surfaces[i]].handle;
                RECT bounds{};
                const bool inside = on_top && have_cursor && IsWindowVisible(handle) &&
                    GetWindowRect(handle, &bounds) && PtInRect(&bounds, cursor) &&
                    (under_cursor == handle || under_cursor == game || under_cursor == overlays[6].handle);
                if (std::exchange(pointer_states[i], inside) != inside)
                    room->setProperty(pointer_properties[i], inside);
            }
            if (have_cursor && (cursor.x != previous_cursor.x || cursor.y != previous_cursor.y)) {
                previous_cursor = cursor;
                // Any pointer motion hands the toolbar back from the keyboard shortcut
                // to hover, including motion that first enters the expanded toolbar.
                if (room->property("toolbarKeyboard").toBool())
                    room->setProperty("toolbarKeyboard", false);
                if (!pointer_states[1] && overlays[1].window)
                    overlays[1].window->setProperty("keyboardInUse", false);
            }
            const int capture = room->property("panelCaptureRevision").toInt();
            if (std::exchange(capture_revision, capture) != capture && on_top) {
                const auto surface = std::ranges::find_if(overlays, [under_cursor](const SpectateOverlay& entry) {
                    return entry.handle && entry.handle == under_cursor;
                });
                if (surface != overlays.end() && surface->window->isVisible()) {
                    const auto snapshot = surface->window->contentItem()->grabToImage();
                    if (snapshot) QObject::connect(snapshot.get(), &QQuickItemGrabResult::ready, room,
                        [room, snapshot] {
                            if (snapshot->image().isNull()) return;
                            QGuiApplication::clipboard()->setImage(snapshot->image());
                            QMetaObject::invokeMethod(room, "panelCopied");
                        }, Qt::SingleShotConnection);
                }
            }
            if (minimized || !GetClientRect(game, &game_rect)) return;
            POINT origin{};
            if (!ClientToScreen(game, &origin)) return;
            OffsetRect(&game_rect, origin.x, origin.y);
            RECT captured{};
            if (FAILED(DwmGetWindowAttribute(game, DWMWA_EXTENDED_FRAME_BOUNDS, &captured, sizeof captured)) ||
                IsRectEmpty(&captured) || captured.left > game_rect.left || captured.top > game_rect.top ||
                captured.right < game_rect.right || captured.bottom < game_rect.bottom)
                captured = game_rect;
            const LONG capture_width = captured.right - captured.left;
            const LONG capture_height = captured.bottom - captured.top;
            if (capture_width <= 0 || capture_height <= 0) return;
            const auto annotation = overlays[6].handle;
            const bool laser = room->property("laserActive").toBool();
            const bool laser_changed = std::exchange(laser_state, laser) != laser;
            if (annotation && !laser && laser_changed && focused == annotation)
                SetForegroundWindow(game);
            if (annotation && IsWindowVisible(annotation)) {
                const auto style = GetWindowLongPtrW(annotation, GWL_EXSTYLE);
                const auto quiet = WS_EX_TRANSPARENT | WS_EX_NOACTIVATE;
                const auto next_style = laser ? style & ~LONG_PTR(quiet) : style | quiet;
                if (style != next_style) {
                    SetWindowLongPtrW(annotation, GWL_EXSTYLE, next_style);
                    SetWindowPos(annotation, nullptr, 0, 0, 0, 0,
                        SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
                }
                if (laser && (laser_changed || focused == game)) SetForegroundWindow(annotation);
                const bool over_picture = on_top && have_cursor &&
                    (under_cursor == game || under_cursor == annotation) && PtInRect(&captured, cursor);
                const auto point = over_picture
                    ? QPointF(double(cursor.x - captured.left) / capture_width,
                              double(cursor.y - captured.top) / capture_height)
                    : QPointF(-1, -1);
                if (room->property("gamePointer").toPointF() != point) room->setProperty("gamePointer", point);
            } else if (room->property("gamePointer").toPointF() != QPointF(-1, -1)) {
                room->setProperty("gamePointer", QPointF(-1, -1));
            }
            const int next = room->property("placementRevision").toInt();
            if (!std::exchange(placement_dirty, false) && next == revision &&
                EqualRect(&previous_game, &game_rect) && EqualRect(&previous_capture, &captured)) return;
            previous_game = game_rect;
            previous_capture = captured;
            room->setProperty("captureClient", QRectF(double(game_rect.left - captured.left) / capture_width,
                double(game_rect.top - captured.top) / capture_height, double(game_rect.right - game_rect.left) / capture_width,
                double(game_rect.bottom - game_rect.top) / capture_height));
            revision = next;
            if (annotation && IsWindowVisible(annotation)) {
                SetWindowPos(annotation, on_top ? HWND_TOPMOST : HWND_NOTOPMOST,
                    captured.left, captured.top, capture_width, capture_height, SWP_NOACTIVATE);
                if (on_top)
                    for (size_t index = 0; index < 6; ++index)
                        if (IsWindowVisible(overlays[index].handle))
                            SetWindowPos(overlays[index].handle, HWND_TOPMOST, 0, 0, 0, 0,
                                SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE);
            }
            MONITORINFO monitor{sizeof(MONITORINFO)};
            RECT available = game_rect;
            if (GetMonitorInfoW(MonitorFromWindow(game, MONITOR_DEFAULTTONEAREST), &monitor)) {
                RECT visible_game{};
                IntersectRect(&visible_game, &game_rect, &monitor.rcMonitor);
                const bool fills_monitor = EqualRect(&visible_game, &monitor.rcMonitor);
                IntersectRect(&available, &game_rect, fills_monitor ? &monitor.rcMonitor : &monitor.rcWork);
            }
            if (IsRectEmpty(&available)) return;
            const auto pixels = static_cast<qreal>(available.right - available.left);
            const int game_width = std::max(1, static_cast<int>(pixels / room->devicePixelRatio()) - 16);
            if (room->property("gameWidth").toInt() != game_width)
                room->setProperty("gameWidth", game_width);
            const bool hosting = room->property("hosting").toBool();
            const LONG height = available.bottom - available.top;
            const QSizeF area(pixels / room->devicePixelRatio(), height / room->devicePixelRatio());
            if (room->property("placementArea").toSizeF() != area)
                room->setProperty("placementArea", area);
            const auto place = [&](const SpectateOverlay& surface, const auto& anchor) {
                RECT bounds{};
                if (!IsWindowVisible(surface.handle) || !GetWindowRect(surface.handle, &bounds)) return;
                const LONG width = bounds.right - bounds.left;
                const LONG window_height = bounds.bottom - bounds.top;
                const auto [x, y] = anchor(width, window_height);
                const LONG left = std::clamp(x, available.left, std::max(available.left, available.right - width));
                const LONG top = std::clamp(y, available.top, std::max(available.top, available.bottom - window_height));
                if (left != bounds.left || top != bounds.top)
                    SetWindowPos(surface.handle, nullptr, left, top, 0, 0, SWP_NOZORDER | SWP_NOSIZE | SWP_NOACTIVATE);
            };
            const auto center = [&](LONG width, LONG window_height) {
                return POINT{(available.right + available.left - width) / 2,
                             (available.bottom + available.top - window_height) / 2};
            };
            place(overlays[0], [&](LONG width, LONG window_height) {
                POINT point = center(width, window_height);
                if (hosting && !room->property("settingsOpen").toBool()) point.y = available.top;
                return point;
            });
            const auto place_dock = [&](const SpectateOverlay& surface) {
                if (!surface.window) return;
                const auto point = surface.window->property("dockPoint").toPointF();
                place(surface, [&](LONG width, LONG window_height) {
                    return POINT{available.left + std::lround(std::max(0.0, pixels - width) * point.x()),
                                 available.top + std::lround(std::max(0L, height - window_height) * point.y())};
                });
            };
            place_dock(overlays[1]);
            place(overlays[2], center);
            place_dock(overlays[3]);
            place(overlays[4], [&](LONG width, LONG window_height) {
                POINT point = center(width, window_height);
                if (room->property("chatVisible").toBool())
                    point.y = available.top + height / 10;
                return point;
            });
            place(overlays[5], [&](LONG width, LONG window_height) {
                RECT toolbar{};
                if (!GetWindowRect(overlays[0].handle, &toolbar)) return center(width, window_height);
                return POINT{toolbar.left + std::lround(room->property("toolbarHintCenter").toReal() * room->devicePixelRatio()) - width / 2,
                             toolbar.top + std::lround(room->property("toolbarHintBottom").toReal() * room->devicePixelRatio()) + 4};
            });
        };
        QObject::connect(&follow, &QTimer::timeout, room, [&] { synchronize(); });
        QObject::connect(&place_after_resize, &QTimer::timeout, room, [&] { synchronize(); });
        QObject::connect(room, SIGNAL(placementRevisionChanged()), &place_after_resize, SLOT(start()),
                         Qt::QueuedConnection);
        const auto schedule_placement = [&] {
            placement_dirty = true;
            if (!place_after_resize.isActive()) place_after_resize.start(0);
        };
        for (const auto& surface : overlays) {
            if (!surface.window) continue;
            QObject::connect(surface.window, &QWindow::widthChanged, &place_after_resize, schedule_placement);
            QObject::connect(surface.window, &QWindow::heightChanged, &place_after_resize, schedule_placement);
            QObject::connect(surface.window, &QWindow::visibleChanged, &place_after_resize, schedule_placement);
        }
        follow.start(16);
        const int result = QGuiApplication::exec();
        qApp->removeNativeEventFilter(&pointer);
        if (embedded) QDir(channel_path).removeRecursively();
        return result;
#else
        return EXIT_FAILURE;
#endif
    }
    engine.setInitialProperties({
        {QStringLiteral("ratcastVersion"), QString::fromLatin1(ratcast::version())},
        {QStringLiteral("libratsVersion"), QString::fromLatin1(ratcast::librats_version())},
        {QStringLiteral("link"), link},
        {QStringLiteral("roomApi"), qEnvironmentVariable("SPECTATE_ROOM_API",
                                                        "http://127.0.0.1:8790")},
        {QStringLiteral("statsEvery"), every},
        {QStringLiteral("dataFolder"), QUrl::fromLocalFile(data)},
        {QStringLiteral("systemInfo"),
         QStringLiteral("Qt %1 · %2 · %3")
             .arg(QString::fromLatin1(qVersion()), QSysInfo::prettyProductName(),
                  QSysInfo::currentCpuArchitecture())},
    });

    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &app,
        [] { QCoreApplication::exit(EXIT_FAILURE); }, Qt::QueuedConnection);
    engine.loadFromModule("Ratcast", "Main");
    if (engine.rootObjects().isEmpty()) return QGuiApplication::exec();
    QObject* window = engine.rootObjects().constFirst();
    if (auto* quick = qobject_cast<QQuickWindow*>(window)) ratcast::app::log_graphics(*quick);
    links.show_to(window);
    QuitTeller quit_teller(window);
    app.installEventFilter(&quit_teller);
    Activity activity(window);
    QObject::connect(window, SIGNAL(toBackground()), &activity, SLOT(to_background()));
    QObject::connect(window, SIGNAL(onItsSideChanged()), &activity, SLOT(on_its_side_changed()));

    return QGuiApplication::exec();
}

#include "main.moc"
