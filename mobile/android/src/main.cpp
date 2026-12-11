#include "build_config.h"
#include "room_session.h"
#include "mobile_microphone.h"
#include "mobile_audio_record.h"
#include "mobile_card_capture.h"
#include "mobile_speaker.h"
#include "call_controller.h"
#include "ratcast/engine/android.h"

#include <QGuiApplication>
#include <QEvent>
#include <QJniEnvironment>
#include <QJniObject>
#include <QJsonArray>
#include <QJsonDocument>
#include <QThread>
#include <QTimer>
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
    Q_PROPERTY(bool screenAvailable READ screenAvailable NOTIFY screenAvailableChanged)
    Q_PROPERTY(bool quitting READ quitting NOTIFY quittingChanged)
    Q_PROPERTY(bool microphoneStarting READ microphoneStarting NOTIFY microphoneStartingChanged)

public:
    explicit MobileActions(ratcast::app::CallController& call) : call_(call) {
        QObject::connect(&cardCapture_, &MobileCardCapture::cardsUpdated,
                         this, &MobileActions::hostDetailChanged);
        QObject::connect(&cardCapture_, &MobileCardCapture::status, this, &MobileActions::showToast);
        QObject::connect(&call_, &ratcast::app::CallController::sharingChanged, this, [this] {
            cardCapture_.setSharing(call_.sharing());
        });
        connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
            cardCapture_.setHostUiVisible(state == Qt::ApplicationActive);
        });
        cardCapture_.setHostUiVisible(QGuiApplication::applicationState() == Qt::ApplicationActive);
        speakerRecovery_.setSingleShot(true);
        connect(&speakerRecovery_, &QTimer::timeout, this, [this] {
            if (inRoom() && recoverSpeaker_) recoverSpeaker_();
        });
        microphoneWatch_.setSingleShot(true);
        connect(&microphoneWatch_, &QTimer::timeout, this, [this] {
            handleMicrophoneReport(microphoneAttempt_, ratcast::Errc::Unavailable);
        });
    }

    bool audioAvailable() const { return SPECTATE_ANDROID_AUDIO; }
    bool quitting() const { return quitting_; }
    bool microphoneStarting() const { return microphoneStarting_; }

    bool screenAvailable() const { return screenAvailable_; }

    void watchScreen(bool enabled) {
        const auto context = QNativeInterface::QAndroidApplication::context();
        if (!context.isValid()) return;
        if (enabled) refreshScreenAvailable();
        QJniObject::callStaticMethod<void>("spectate/mobile/ScreenEvents", "watch",
            "(Landroid/content/Context;Z)V", context.object(), jboolean(enabled));
    }

    Q_INVOKABLE void refreshScreenAvailable() {
        const auto context = QNativeInterface::QAndroidApplication::context();
        if (context.isValid())
            setScreenAvailable(QJniObject::callStaticMethod<jboolean>(
                "spectate/mobile/ScreenEvents", "isReady", "(Landroid/content/Context;)Z",
                context.object()));
    }

    void setScreenAvailable(bool ready) {
        if (screenAvailable_ == ready) return;
        screenAvailable_ = ready;
        if (!ready) cardCapture_.clear();
        Q_EMIT screenAvailableChanged();
    }

    MobileMicrophone::Report microphoneReporter() {
        const auto attempt = microphoneAttempt_;
        return [this, attempt](std::optional<ratcast::Errc> failure) {
            QMetaObject::invokeMethod(this, [this, attempt, failure] {
                handleMicrophoneReport(attempt, failure);
            }, Qt::QueuedConnection);
        };
    }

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
                "(Landroid/app/Activity;ZZZZZ)V", activity.object(), jboolean(shown),
                jboolean(call_.muted()), jboolean(call_.camera()), jboolean(audioAvailable()),
                jboolean(microphoneStarting()));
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

    void setSpeakerRecovery(std::function<void()> recovery) { recoverSpeaker_ = std::move(recovery); }

    Q_INVOKABLE bool captureStopping() const { return cardCapture_.captureStopping(); }

    void overlayCommand(int action) {
        if (!inRoom() || !call_.sharing()) return;
        switch (action) {
            case 1: toggleMicrophone(); break;
            case 2: toggleCamera(); break;
            case 3: Q_EMIT stopSharingRequested(); break;
            case 4: Q_EMIT closeRoomRequested(); break;
        }
    }

    MobileCardCapture& cardCapture() { return cardCapture_; }

    void overlayDetail(int kind, const QString& geometry) {
        if (!inRoom() || !call_.sharing() || !screenAvailable_) return;
        const QJsonArray boxes = QJsonDocument::fromJson(geometry.toUtf8()).array();
        if (boxes.size() != 2) return;
        const auto box = [](const QJsonValue& data) {
            const auto rect = data.toArray();
            if (rect.size() != 4) return QRectF{};
            return QRectF(rect.at(0).toDouble(-1), rect.at(1).toDouble(-1),
                          rect.at(2).toDouble(-1), rect.at(3).toDouble(-1));
        };
        cardCapture_.request(kind, box(boxes.at(0)), box(boxes.at(1)));
    }

    void detailRecognized(qint64 request, const QString& name, const QString& details, int health) {
        if (inRoom() && call_.sharing() && screenAvailable_)
            cardCapture_.recognized(request, name, details, health);
    }

    void overlayStroke(const QString& points, bool point, qint64 id) {
        if (inRoom() && call_.sharing()) Q_EMIT hostStroke(points, point, id);
    }

    Q_INVOKABLE void toBackground() {
        auto activity = QNativeInterface::QAndroidApplication::context();
        if (activity.isValid()) activity.callMethod<void>("keepInBackground");
    }

    Q_INVOKABLE void setHosting(bool hosting) {
        const auto activity = QNativeInterface::QAndroidApplication::context();
        if (activity.isValid()) activity.callMethod<void>("setHosting", jboolean(hosting));
    }

    Q_INVOKABLE bool shareEndedOnScreenOff() const {
        const auto context = QNativeInterface::QAndroidApplication::context();
        return context.isValid() && QJniObject::callStaticMethod<jboolean>(
            "ratcast/engine/ProjectionService", "endedOnScreenOff",
            "(Landroid/content/Context;)Z", context.object());
    }

    Q_INVOKABLE QString backgroundReport() {
        auto context = QNativeInterface::QAndroidApplication::context();
        if (!context.isValid()) return {};
        const auto projection = QJniObject::callStaticObjectMethod("ratcast/engine/ProjectionService", "report",
            "(Landroid/content/Context;)Ljava/lang/String;", context.object()).toString();
        const auto automatic = cardCapture_.automaticReport();
        if (automatic.isEmpty()) return projection;
        return projection.isEmpty() ? automatic : projection + QLatin1Char('\n') + automatic;
    }

    Q_INVOKABLE bool openGame() {
        if (inRoom()) refreshCallService();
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
                refreshCallService();
                requestCamera();
            });
        } else {
            refreshCallService();
            requestCamera();
        }
    }

    Q_INVOKABLE void toggleMicrophone() {
        if (!audioAvailable() || !inRoom() || microphonePending_) return;
        if (!call_.muted()) {
            resetMicrophoneAttempt();
            call_.setMuted(true);
            speakerRecovery_.start(260);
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
        resetMicrophoneAttempt();
        cameraPending_ = false;
        speakerRecovery_.stop();
        cardCapture_.clear();
        updateOverlay(false);
    }

Q_SIGNALS:
    void stopSharingRequested();
    void closeRoomRequested();
    void microphoneDenied();
    void microphoneFailed(const QString& message);
    void microphoneStartingChanged();
    void hostDetailChanged(const QVariantList& cards, double frame);
    void hostStroke(const QString& points, bool point, qint64 id);
    void screenAvailableChanged();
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
        ++microphoneAttempt_;
        setMicrophoneStarting(true);
        call_.setMuted(false);
        microphoneWatch_.start(3500);
    }

    void resetMicrophoneAttempt() {
        ++microphoneAttempt_;
        microphoneWatch_.stop();
        setMicrophoneStarting(false);
    }

    void setMicrophoneStarting(bool starting) {
        if (microphoneStarting_ == starting) return;
        microphoneStarting_ = starting;
        Q_EMIT microphoneStartingChanged();
    }

    void handleMicrophoneReport(quint64 attempt, std::optional<ratcast::Errc> failure) {
        if (attempt != microphoneAttempt_ || !inRoom() || call_.muted()) return;
        microphoneWatch_.stop();
        if (!failure) {
            setMicrophoneStarting(false);
            speakerRecovery_.start(260);
            return;
        }
        resetMicrophoneAttempt();
        call_.setMuted(true);
        speakerRecovery_.start(260);
        const QString message = failure == ratcast::Errc::Cancelled
            ? tr("系统暂停了录音，请检查麦克风开关或其它正在录音的应用。")
            : tr("麦克风暂时无法采集，请检查权限和音频设备后重试。");
        if (QGuiApplication::applicationState() != Qt::ApplicationActive) showToast(message);
        Q_EMIT microphoneFailed(message);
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
    MobileCardCapture cardCapture_;
    QTimer microphoneWatch_;
    QTimer speakerRecovery_;
    std::function<void()> recoverSpeaker_;
    quint64 microphoneAttempt_ = 0;
    bool microphonePending_ = false;
    bool microphoneStarting_ = false;
    bool cameraPending_ = false;
    bool quitting_ = false;
    bool screenAvailable_ = true;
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

extern "C" JNIEXPORT void JNICALL Java_spectate_mobile_GameOverlay_detail(
        JNIEnv*, jclass, jint kind, jstring geometry) {
    if (auto* app = QCoreApplication::instance()) {
        const QString boxes = QJniObject(geometry).toString();
        QMetaObject::invokeMethod(app, [kind, boxes] {
            if (actionsForOverlay) actionsForOverlay->overlayDetail(kind, boxes);
        }, Qt::QueuedConnection);
    }
}

extern "C" JNIEXPORT void JNICALL Java_spectate_mobile_ScreenCardReader_finished(
        JNIEnv*, jclass, jlong request, jstring name, jstring details, jint health) {
    if (auto* app = QCoreApplication::instance()) {
        const QString title = QJniObject(name).toString();
        const QString text = QJniObject(details).toString();
        QMetaObject::invokeMethod(app, [request, title, text, health] {
            if (actionsForOverlay) actionsForOverlay->detailRecognized(request, title, text, health);
        }, Qt::QueuedConnection);
    }
}

extern "C" JNIEXPORT void JNICALL Java_spectate_mobile_ScreenEvents_readyChanged(
        JNIEnv*, jclass, jboolean ready) {
    if (auto* app = QCoreApplication::instance())
        QMetaObject::invokeMethod(app, [ready] {
            if (actionsForOverlay) actionsForOverlay->setScreenAvailable(ready);
        }, Qt::QueuedConnection);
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
    MobileActions actions(call);
    auto environment = ratcast::app::CallController::Environment::system();
    environment.ask_microphone = {};
    environment.ask_camera = {};
    environment.open_system_sound = {}; // Android cannot capture a system echo source in a call.
    environment.open_microphone = [audioWorker, &actions, format = environment.voice.microphone](
            const std::string&) -> std::unique_ptr<ratcast::AudioSource> {
        return std::make_unique<MobileMicrophone>(
            *audioWorker, std::make_unique<MobileAudioRecord>(format), actions.microphoneReporter());
    };
    environment.open_speaker = [audioWorker, &actions, open = std::move(environment.open_speaker)](
            const std::string& device) -> std::unique_ptr<ratcast::AudioOutput> {
        auto output = open(device);
        if (!output) return nullptr;
        auto speaker = std::make_unique<MobileSpeaker>(std::move(output));
        actions.setSpeakerRecovery(speaker->recovery(*audioWorker));
        return speaker;
    };
    environment.open_share = [tap = actions.cardCapture().sourceTap(), open = std::move(environment.open_share)](
            const ratcast::ScreenShareConfig& config, std::stop_token stop) {
        auto sources = open(config, stop);
        if (sources && sources->pictures) sources->pictures = tap(std::move(sources->pictures));
        return sources;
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
    actionsForOverlay = &actions;
    actions.watchScreen(true);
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
    actions.watchScreen(false);
    actions.onLeave();
    call.leave();
    QMetaObject::invokeMethod(audioWorker, [] {}, Qt::BlockingQueuedConnection);
    audioThread.quit();
    audioThread.wait();
    return result;
}

#include "main.moc"
