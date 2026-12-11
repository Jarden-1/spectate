#include "build_config.h"
#include "room_session.h"
#include "mobile_microphone.h"
#include "call_controller.h"
#include "ratcast/engine/android.h"

#include <QGuiApplication>
#include <QEvent>
#include <QJniEnvironment>
#include <QJniObject>
#include <QThread>
#include <QPermissions>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QSettings>
#include <QStyleHints>
#include <QVariant>

#include <utility>

class MobileActions final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool audioAvailable READ audioAvailable CONSTANT)
    Q_PROPERTY(bool quitting READ quitting NOTIFY quittingChanged)

public:
    explicit MobileActions(ratcast::app::CallController& call) : call_(call) {}

    bool audioAvailable() const { return SPECTATE_ANDROID_AUDIO; }
    bool quitting() const { return quitting_; }

    Q_INVOKABLE bool overlayAllowed() const {
        const auto context = QNativeInterface::QAndroidApplication::context();
        return context.isValid() && QJniObject::callStaticMethod<jboolean>(
            "spectate/mobile/GameOverlay", "allowed", "(Landroid/content/Context;)Z", context.object());
    }

    Q_INVOKABLE void requestOverlay() {
        const auto context = QNativeInterface::QAndroidApplication::context();
        if (context.isValid())
            QJniObject::callStaticMethod<void>("spectate/mobile/GameOverlay", "request",
                "(Landroid/content/Context;)V", context.object());
    }

    Q_INVOKABLE void updateOverlay(bool shown) {
        const auto activity = QNativeInterface::QAndroidApplication::context();
        if (activity.isValid())
            QJniObject::callStaticMethod<void>("spectate/mobile/GameOverlay", "update",
                "(Landroid/app/Activity;ZZZZ)V", activity.object(), jboolean(shown),
                jboolean(call_.muted()), jboolean(call_.camera()), jboolean(audioAvailable()));
    }

    Q_INVOKABLE void displayMarks(const QString& marks) {
        QJniObject::callStaticMethod<void>("spectate/mobile/GameOverlay", "marks",
            "(Ljava/lang/String;)V", QJniObject::fromString(marks).object());
    }

    Q_INVOKABLE void prepareHostMedia() { refreshCallService(); }

    Q_INVOKABLE void toggleCamera() {
        if (!inRoom() || cameraPending_) return;
        if (call_.camera()) {
            call_.setCamera(false);
            return;
        }
        const QCameraPermission permission;
        if (qApp->checkPermission(permission) == Qt::PermissionStatus::Granted) {
            refreshCallService();
            call_.setCamera(true);
            return;
        }
        if (QGuiApplication::applicationState() != Qt::ApplicationActive) {
            showToast(tr("请返回 Spectate 允许使用摄像头。"));
            return;
        }
        cameraPending_ = true;
        qApp->requestPermission(permission, this, [this](const QPermission& response) {
            if (!std::exchange(cameraPending_, false) || !inRoom()) return;
            if (response.status() == Qt::PermissionStatus::Granted) {
                refreshCallService();
                call_.setCamera(true);
            } else {
                showToast(tr("摄像头权限关闭，可在系统设置中开启。"));
            }
        });
    }

    void overlayCommand(int action) {
        if (!inRoom() || !call_.sharing()) return;
        switch (action) {
            case 1: toggleMicrophone(); break;
            case 2: toggleCamera(); break;
            case 3: call_.stopSharing(); break;
        }
    }

    void overlayStroke(const QString& points, bool point, qint64 id) {
        if (inRoom() && call_.sharing()) Q_EMIT hostStroke(points, point, id);
    }

    Q_INVOKABLE void toBackground() {
        auto activity = QNativeInterface::QAndroidApplication::context();
        if (activity.isValid()) activity.callMethod<jboolean>("moveTaskToBack", jboolean(true));
    }

    Q_INVOKABLE QString backgroundReport() {
        auto context = QNativeInterface::QAndroidApplication::context();
        if (!context.isValid()) return {};
        return QJniObject::callStaticObjectMethod("ratcast/engine/ProjectionService", "report",
            "(Landroid/content/Context;)Ljava/lang/String;", context.object()).toString();
    }

    Q_INVOKABLE bool openGame() {
        auto context = QNativeInterface::QAndroidApplication::context();
        return context.isValid() &&
               QJniObject::callStaticMethod<jboolean>("spectate/mobile/GameLauncher", "open",
                                                    "(Landroid/content/Context;)Z", context.object());
    }

    Q_INVOKABLE void setWide(bool wide) {
        auto activity = QNativeInterface::QAndroidApplication::context();
        if (activity.isValid()) {
            activity.callMethod<void>("setRequestedOrientation", jint(wide ? 6 : -1));
            QJniObject::callStaticMethod<void>("spectate/mobile/GameLauncher", "setWatching",
                "(Landroid/content/Context;Z)V", activity.object(), jboolean(wide));
        }
    }

    Q_INVOKABLE void setCaptureQuality(bool detail) {
        QJniObject::callStaticMethod<void>("ratcast/engine/ScreenShare", "setQuality", "(Z)V",
                                          jboolean(detail));
    }

    Q_INVOKABLE void requestRoomPermissions() {
        if (asked_ || !inRoom()) return;
        asked_ = true;
        if (audioAvailable() && qApp->checkPermission(QMicrophonePermission{}) == Qt::PermissionStatus::Undetermined) {
            qApp->requestPermission(QMicrophonePermission{}, this, [this](const QPermission&) {
                requestCamera();
            });
        } else {
            requestCamera();
        }
    }

    Q_INVOKABLE void toggleMicrophone() {
        if (!audioAvailable() || !inRoom() || microphonePending_) return;
        if (!call_.muted()) {
            call_.setMuted(true);
            return;
        }
        const QMicrophonePermission permission;
        if (qApp->checkPermission(permission) == Qt::PermissionStatus::Granted) {
            unmute();
            return;
        }
        if (QGuiApplication::applicationState() != Qt::ApplicationActive) {
            showToast(tr("请返回 Spectate 允许使用麦克风。"));
            return;
        }
        microphonePending_ = true;
        qApp->requestPermission(permission, this, [this](const QPermission& response) {
            if (!microphonePending_) return;
            microphonePending_ = false;
            if (!inRoom()) return;
            if (response.status() == Qt::PermissionStatus::Granted)
                unmute();
            else
                Q_EMIT microphoneDenied();
        });
    }

    Q_INVOKABLE void onLeave() {
        microphonePending_ = false;
        cameraPending_ = false;
        updateOverlay(false);
    }

Q_SIGNALS:
    void microphoneDenied();
    void hostStroke(const QString& points, bool point, qint64 id);
    void quittingChanged();

private:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::Quit && !quitting_) {
            quitting_ = true;
            Q_EMIT quittingChanged();
        }
        return QObject::eventFilter(watched, event);
    }

    bool inRoom() const { return call_.state() == ratcast::app::CallController::State::InRoom; }

    void showToast(const QString& message) {
        const auto context = QNativeInterface::QAndroidApplication::context();
        if (context.isValid())
            QJniObject::callStaticMethod<void>("spectate/mobile/GameOverlay", "toast",
                "(Landroid/content/Context;Ljava/lang/String;)V", context.object(),
                QJniObject::fromString(message).object());
    }

    void refreshCallService() {
        if (QGuiApplication::applicationState() != Qt::ApplicationActive) return;
        auto context = QNativeInterface::QAndroidApplication::context();
        const auto hold = QJniObject::fromString(QStringLiteral("call"));
        if (context.isValid())
            QJniObject::callStaticMethod<jboolean>("ratcast/engine/CallService", "hold",
                "(Landroid/content/Context;Ljava/lang/String;J)Z", context.object(), hold.object(),
                jlong(0));
    }

    void unmute() {
        refreshCallService();
        call_.setMuted(false);
    }

    void requestCamera() {
        const QCameraPermission permission;
        if (inRoom() && qApp->checkPermission(permission) == Qt::PermissionStatus::Undetermined)
            qApp->requestPermission(permission, this, [this](const QPermission&) {
                if (inRoom()) refreshCallService();
            });
    }

    ratcast::app::CallController& call_;
    bool asked_ = false;
    bool microphonePending_ = false;
    bool cameraPending_ = false;
    bool quitting_ = false;
};

namespace {
MobileActions* actionsForOverlay = nullptr; // Accessed only on Qt's UI thread.
}

extern "C" JNIEXPORT void JNICALL Java_spectate_mobile_GameOverlay_command(JNIEnv*, jclass, jint action) {
    if (auto* app = QCoreApplication::instance())
        QMetaObject::invokeMethod(app, [action] {
            if (actionsForOverlay) actionsForOverlay->overlayCommand(action);
        }, Qt::QueuedConnection);
}

extern "C" JNIEXPORT void JNICALL Java_spectate_mobile_GameOverlay_stroke(
        JNIEnv*, jclass, jstring points, jboolean point, jlong id) {
    if (auto* app = QCoreApplication::instance()) {
        const QString value = QJniObject(points).toString();
        QMetaObject::invokeMethod(app, [value, point, id] {
            if (actionsForOverlay) actionsForOverlay->overlayStroke(value, point, id);
        }, Qt::QueuedConnection);
    }
}

int main(int argc, char* argv[]) {
    QGuiApplication app(argc, argv);
    ratcast::android::attach(QJniEnvironment::javaVM(),
                            QNativeInterface::QAndroidApplication::context().object());
    app.styleHints()->setColorScheme(Qt::ColorScheme::Dark);
    app.setOrganizationName(QStringLiteral("Bazaar Spectate"));
    app.setApplicationName(QStringLiteral("Spectate Mobile"));
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    RoomSession room(QUrl(QStringLiteral(SPECTATE_ANDROID_ROOM_API)));
    QThread audioThread;
    auto* audioWorker = new QObject;
    audioWorker->moveToThread(&audioThread);
    QObject::connect(&audioThread, &QThread::finished, audioWorker, &QObject::deleteLater);
    audioThread.start();
    ratcast::app::CallController call;
    auto environment = ratcast::app::CallController::Environment::system();
    environment.ask_microphone = {};
    environment.ask_camera = {};
    environment.open_system_sound = {}; // Android cannot capture a system echo source in a call.
    environment.open_microphone = [audioWorker, open = std::move(environment.open_microphone)](
            const std::string& device) -> std::unique_ptr<ratcast::AudioSource> {
        auto source = open(device);
        return source ? std::make_unique<MobileMicrophone>(*audioWorker, std::move(source)) : nullptr;
    };
    call.setEnvironment(std::move(environment));
    call.setProperty("gameCompanion", true);
    call.setMuted(true);
    const auto nicknameKey = QStringLiteral("profile/nickname");
    const QString savedNickname = QSettings().value(nicknameKey).toString();
    if (!savedNickname.isEmpty()) call.setName(savedNickname);
    QObject::connect(&room, &RoomSession::nicknameFinished, &call,
                     [&call, nicknameKey](const QString& name, const QString& error) {
        if (!error.isEmpty() || name.isEmpty()) return;
        QSettings().setValue(nicknameKey, name);
        call.setName(name);
    });
    MobileActions actions(call);
    actionsForOverlay = &actions;
    app.installEventFilter(&actions);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({
        {QStringLiteral("roomSession"), QVariant::fromValue(&room)},
        {QStringLiteral("call"), QVariant::fromValue(&call)},
        {QStringLiteral("actions"), QVariant::fromValue(&actions)},
    });
    engine.loadFromModule(QStringLiteral("Spectate.Mobile"), QStringLiteral("Main"));
    const int result = engine.rootObjects().isEmpty() ? 1 : app.exec();
    actionsForOverlay = nullptr;
    actions.onLeave();
    call.leave();
    QMetaObject::invokeMethod(audioWorker, [] {}, Qt::BlockingQueuedConnection);
    audioThread.quit();
    audioThread.wait();
    return result;
}

#include "main.moc"
