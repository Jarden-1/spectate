#include "build_config.h"
#include "room_session.h"
#include "call_controller.h"
#include "ratcast/engine/android.h"

#include <QGuiApplication>
#include <QEvent>
#include <QJniEnvironment>
#include <QJniObject>
#include <QPermissions>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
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

    Q_INVOKABLE void onLeave() { microphonePending_ = false; }

Q_SIGNALS:
    void microphoneDenied();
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

    void unmute() {
        auto context = QNativeInterface::QAndroidApplication::context();
        const auto hold = QJniObject::fromString(QStringLiteral("call"));
        if (context.isValid())
            QJniObject::callStaticMethod<jboolean>("ratcast/engine/CallService", "hold",
                "(Landroid/content/Context;Ljava/lang/String;J)Z", context.object(), hold.object(),
                jlong(0));
        call_.setMuted(false);
    }

    void requestCamera() {
        const QCameraPermission permission;
        if (inRoom() && qApp->checkPermission(permission) == Qt::PermissionStatus::Undetermined)
            qApp->requestPermission(permission, this, [](const QPermission&) {});
    }

    ratcast::app::CallController& call_;
    bool asked_ = false;
    bool microphonePending_ = false;
    bool quitting_ = false;
};

int main(int argc, char* argv[]) {
    QGuiApplication app(argc, argv);
    ratcast::android::attach(QJniEnvironment::javaVM(),
                            QNativeInterface::QAndroidApplication::context().object());
    app.styleHints()->setColorScheme(Qt::ColorScheme::Dark);
    app.setOrganizationName(QStringLiteral("Bazaar Spectate"));
    app.setApplicationName(QStringLiteral("Spectate Mobile"));
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    RoomSession room(QUrl(QStringLiteral(SPECTATE_ANDROID_ROOM_API)));
    ratcast::app::CallController call;
    auto environment = ratcast::app::CallController::Environment::system();
    environment.ask_microphone = {};
    call.setEnvironment(std::move(environment));
    call.setProperty("gameCompanion", true);
    call.setMuted(true);
    MobileActions actions(call);
    app.installEventFilter(&actions);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({
        {QStringLiteral("roomSession"), QVariant::fromValue(&room)},
        {QStringLiteral("call"), QVariant::fromValue(&call)},
        {QStringLiteral("actions"), QVariant::fromValue(&actions)},
    });
    engine.loadFromModule(QStringLiteral("Spectate.Mobile"), QStringLiteral("Main"));
    return engine.rootObjects().isEmpty() ? 1 : app.exec();
}

#include "main.moc"
