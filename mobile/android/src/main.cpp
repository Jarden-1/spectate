#include "build_config.h"
#include "call_controller.h"
#include "mobile_audio_record.h"
#include "mobile_card_capture.h"
#include "mobile_encoder.h"
#include "mobile_microphone.h"
#include "mobile_speaker.h"
#include "ratcast/engine/android.h"
#include "room_session.h"

#include <QEvent>
#include <QGuiApplication>
#include <QJniEnvironment>
#include <QJniObject>
#include <QPermissions>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QSettings>
#include <QStringList>
#include <QStyleHints>
#include <QThread>
#include <QTimer>
#include <QVariant>

#include <utility>

class MobileActions final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool audioAvailable READ audioAvailable CONSTANT)
    Q_PROPERTY(bool screenAvailable READ screenAvailable NOTIFY screenAvailableChanged)
    Q_PROPERTY(bool quitting READ quitting NOTIFY quittingChanged)
    Q_PROPERTY(bool microphoneStarting READ microphoneStarting NOTIFY microphoneStartingChanged)

public:
    MobileActions(ratcast::app::CallController& call, RoomSession& room)
        : call_(call), room_(room) {
        QObject::connect(&cardCapture_, &MobileCardCapture::cardsUpdated, this,
                         &MobileActions::hostDetailChanged);
        QObject::connect(&call_, &ratcast::app::CallController::sharingChanged, this, [this] {
            cardCapture_.setSharing(call_.sharing());
            if (!call_.sharing()) room_.sendCards({}, call_.annotationClock());
        });
        connect(
            qApp, &QGuiApplication::applicationStateChanged, this,
            [this](Qt::ApplicationState state) {
                cardCapture_.setHostUiVisible(!screenAvailable_ || state == Qt::ApplicationActive);
            });
        cardCapture_.setHostUiVisible(QGuiApplication::applicationState() == Qt::ApplicationActive);
        connect(call_.chat(), &QAbstractItemModel::rowsInserted, this,
                [this](const QModelIndex&, int first, int last) {
                    if (overlayRoom_.isEmpty() || !call_.sharing() || !screenAvailable_) return;
                    using Chat = ratcast::app::ChatModel;
                    auto* chat = call_.chat();
                    for (int row = first; row <= last; ++row) {
                        const auto index = chat->index(row);
                        const auto name = chat->data(index, Chat::NameRole).toString().simplified();
                        const auto body = chat->data(index, Chat::TextRole).toString().simplified();
                        if (body.isEmpty()) continue;
                        const auto label = (name.isEmpty() ? tr("观众") : name.left(32)) +
                                           QStringLiteral("　") + body;
                        QJniObject::callStaticMethod<void>(
                            "spectate/mobile/GameOverlay", "message",
                            "(Ljava/lang/String;Ljava/lang/String;)V",
                            QJniObject::fromString(overlayRoom_).object(),
                            QJniObject::fromString(label.left(256)).object());
                    }
                });
        uiPulse_.setInterval(500);
        connect(&uiPulse_, &QTimer::timeout, this, [this] {
            if (call_.sharing() && MobileEncoder::stalled()) {
                markUi(tr("硬件编码超时，保留房间并停止共享"));
                Q_EMIT encoderStalled();
            }
            QJniObject::callStaticMethod<void>("spectate/mobile/StallDiagnostics", "pulse", "(Z)V",
                                               jboolean(inRoom()));
        });
        uiPulse_.start();
        speakerRecovery_.setSingleShot(true);
        connect(&speakerRecovery_, &QTimer::timeout, this, [this] {
            if (inRoom() && recoverSpeaker_) recoverSpeaker_();
        });
        microphoneWatch_.setSingleShot(true);
        connect(&microphoneWatch_, &QTimer::timeout, this,
                [this] { handleMicrophoneReport(microphoneAttempt_, ratcast::Errc::Unavailable); });
    }

    bool audioAvailable() const { return SPECTATE_ANDROID_AUDIO; }
    bool quitting() const { return quitting_; }
    bool microphoneStarting() const { return microphoneStarting_; }

    bool screenAvailable() const { return screenAvailable_; }

    Q_INVOKABLE void updateLobby(bool available, bool manual) {
        const auto activity = QNativeInterface::QAndroidApplication::context();
        if (activity.isValid())
            activity.callMethod<void>("updateLobby", jboolean(available), jboolean(manual));
    }

    Q_INVOKABLE void markUi(const QString& step) {
        QJniObject::callStaticMethod<void>("spectate/mobile/StallDiagnostics", "mark",
                                           "(Ljava/lang/String;)V",
                                           QJniObject::fromString(step).object());
    }

    void watchScreen(bool enabled) {
        const auto context = QNativeInterface::QAndroidApplication::context();
        if (!context.isValid()) return;
        if (enabled) refreshScreenAvailable();
        QJniObject::callStaticMethod<void>("spectate/mobile/ScreenEvents", "watch",
                                           "(Landroid/content/Context;Z)V", context.object(),
                                           jboolean(enabled));
    }

    Q_INVOKABLE void refreshScreenAvailable() {
        const auto context = QNativeInterface::QAndroidApplication::context();
        if (context.isValid())
            QJniObject::callStaticMethod<void>("spectate/mobile/ScreenEvents", "refresh",
                                               "(Landroid/content/Context;)V", context.object());
    }

    void setScreenAvailable(bool ready) {
        if (screenAvailable_ == ready) return;
        screenAvailable_ = ready;
        cardCapture_.setHostUiVisible(!ready ||
                                      QGuiApplication::applicationState() == Qt::ApplicationActive);
        Q_EMIT screenAvailableChanged();
    }

    MobileMicrophone::Report microphoneReporter() {
        const auto attempt = microphoneAttempt_;
        return [this, attempt](std::optional<ratcast::Errc> failure) {
            QMetaObject::invokeMethod(
                this, [this, attempt, failure] { handleMicrophoneReport(attempt, failure); },
                Qt::QueuedConnection);
        };
    }

    Q_INVOKABLE bool overlayAllowed() const {
        const auto context = QNativeInterface::QAndroidApplication::context();
        return context.isValid() && QJniObject::callStaticMethod<jboolean>(
                                        "spectate/mobile/GameOverlay", "allowed",
                                        "(Landroid/content/Context;)Z", context.object());
    }

    Q_INVOKABLE void requestOverlay() {
        const auto context = QNativeInterface::QAndroidApplication::context();
        if (context.isValid())
            QJniObject::callStaticMethod<void>("spectate/mobile/GameOverlay", "request",
                                               "(Landroid/content/Context;)V", context.object());
    }

    void sendChat(const QString& room, const QString& text, jlong request, int attempt = 0) {
        if (!QJniObject::callStaticMethod<jboolean>("spectate/mobile/OverlayChat", "pending",
                                                    "(J)Z", request))
            return;
        const bool active = inRoom() && screenAvailable_ && call_.sharing() && !room.isEmpty() &&
                            room == overlayRoom_;
        int recipients = 0;
        if (active) {
            for (const auto& member : call_.memberList().members())
                if (!member.reconnecting) ++recipients;
        }
        // MediaSession::say also succeeds with zero recipients. Wait for
        // membership to catch up, but never resend an accepted message.
        if (active && !recipients && attempt < 20) {
            QTimer::singleShot(250, this,
                               [this, room, text, request, attempt, epoch = overlayEpoch_] {
                                   if (epoch == overlayEpoch_)
                                       sendChat(room, text, request, attempt + 1);
                               });
            return;
        }
        const bool accepted = recipients && !text.trimmed().isEmpty() && text.size() <= 120 &&
                              call_.say(text.trimmed());
        chatReport_ = tr("最近弹幕　已连接观众 %1，%2")
                          .arg(recipients)
                          .arg(accepted ? tr("已提交房间聊天") : tr("未提交"));
        QJniObject::callStaticMethod<void>(
            "spectate/mobile/GameOverlay", "chatResult", "(Ljava/lang/String;JZ)V",
            QJniObject::fromString(room).object(), request, jboolean(accepted));
    }

    Q_INVOKABLE void updateOverlay(bool shown, const QString& code) {
        if (!shown || overlayRoom_ != code) ++overlayEpoch_;
        overlayRoom_ = shown ? code : QString{};
        const auto activity = QNativeInterface::QAndroidApplication::context();
        if (activity.isValid())
            QJniObject::callStaticMethod<void>(
                "spectate/mobile/GameOverlay", "update",
                "(Landroid/app/Activity;Ljava/lang/String;ZZZZZ)V", activity.object(),
                QJniObject::fromString(overlayRoom_).object(), jboolean(shown),
                jboolean(call_.muted()), jboolean(call_.camera()), jboolean(audioAvailable()),
                jboolean(microphoneStarting()));
    }

    Q_INVOKABLE void showResumeControl(bool visible) {
        const auto activity = QNativeInterface::QAndroidApplication::context();
        if (activity.isValid())
            QJniObject::callStaticMethod<void>("spectate/mobile/GameOverlay", "resumeControl",
                                               "(Landroid/app/Activity;Z)V", activity.object(),
                                               jboolean(visible));
    }

    Q_INVOKABLE void displayMarks(const QString& marks) {
        QJniObject::callStaticMethod<void>("spectate/mobile/GameOverlay", "marks",
                                           "(Ljava/lang/String;)V",
                                           QJniObject::fromString(marks).object());
    }

    Q_INVOKABLE bool prepareHostMedia() {
        markUi(tr("开始共享"));
        refreshCallService();
        cardCapture_.warmAutomatic();
        return audioAvailable() &&
               qApp->checkPermission(QMicrophonePermission{}) == Qt::PermissionStatus::Granted;
    }

    Q_INVOKABLE void toggleCamera() {
        if (!inRoom() || cameraPending_) return;
        markUi(tr("切换摄像头"));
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
        qApp->requestPermission(permission, this,
                                [this, room = roomGeneration_](const QPermission& response) {
                                    if (room != roomGeneration_) return;
                                    if (!std::exchange(cameraPending_, false) || !inRoom()) return;
                                    if (response.status() == Qt::PermissionStatus::Granted) {
                                        refreshCallService();
                                        call_.setCamera(true);
                                    } else {
                                        showToast(tr("摄像头权限关闭，可在系统设置中开启。"));
                                    }
                                });
    }

    void setSpeakerRecovery(std::function<void()> recovery) {
        recoverSpeaker_ = std::move(recovery);
    }

    Q_INVOKABLE bool captureStopping() const {
        return cardCapture_.captureStopping() || MobileEncoder::stopping();
    }

    void overlayCommand(int action) {
        if (!inRoom()) return;
        if (action == 5 && !call_.sharing()) {
            Q_EMIT resumeSharingRequested();
            return;
        }
        if (!call_.sharing()) return;
        switch (action) {
            case 1: toggleMicrophone(); break;
            case 2: toggleCamera(); break;
            case 3: Q_EMIT stopSharingRequested(); break;
            case 4: Q_EMIT closeRoomRequested(); break;
        }
    }

    MobileCardCapture& cardCapture() { return cardCapture_; }

    void overlayStroke(const QString& points, bool point, qint64 id) {
        if (inRoom() && call_.sharing()) Q_EMIT hostStroke(points, point, id);
    }

    Q_INVOKABLE void toBackground() {
        auto activity = QNativeInterface::QAndroidApplication::context();
        if (activity.isValid()) activity.callMethod<void>("keepInBackground");
    }

    Q_INVOKABLE void setHostDirectory(const QString& directory) {
        call_.setProperty("mobileHostDirectory", directory);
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
        const auto projection =
            QJniObject::callStaticObjectMethod("ratcast/engine/ProjectionService", "report",
                                               "(Landroid/content/Context;)Ljava/lang/String;",
                                               context.object())
                .toString();
        const auto automatic = cardCapture_.automaticReport();
        const auto stall = QJniObject::callStaticObjectMethod(
                               "spectate/mobile/StallDiagnostics", "report",
                               "(Landroid/content/Context;)Ljava/lang/String;", context.object())
                               .toString();
        QStringList report;
        for (const auto& part : {projection, automatic, room_.cardReport(), chatReport_, stall})
            if (!part.isEmpty()) report.append(part);
        return report.join(QLatin1Char('\n'));
    }

    Q_INVOKABLE bool openGame() {
        if (inRoom()) refreshCallService();
        auto context = QNativeInterface::QAndroidApplication::context();
        return context.isValid() && QJniObject::callStaticMethod<jboolean>(
                                        "spectate/mobile/GameLauncher", "open",
                                        "(Landroid/content/Context;)Z", context.object());
    }

    Q_INVOKABLE void setWide(bool wide) {
        auto activity = QNativeInterface::QAndroidApplication::context();
        if (activity.isValid()) {
            activity.callMethod<void>("setRequestedOrientation", jint(wide ? 6 : -1));
            QJniObject::callStaticMethod<void>("spectate/mobile/GameLauncher", "setWatching",
                                               "(Landroid/content/Context;Z)V", activity.object(),
                                               jboolean(wide));
        }
    }

    Q_INVOKABLE void setCaptureQuality(int longestSide) {
        QJniObject::callStaticMethod<void>("ratcast/engine/ScreenShare", "setQuality", "(I)V",
                                           jint(longestSide));
    }

    Q_INVOKABLE void requestRoomPermissions() {
        if (asked_ || !inRoom()) return;
        asked_ = true;
        if (audioAvailable() &&
            qApp->checkPermission(QMicrophonePermission{}) == Qt::PermissionStatus::Undetermined) {
            qApp->requestPermission(QMicrophonePermission{}, this,
                                    [this, room = roomGeneration_](const QPermission&) {
                                        if (room != roomGeneration_ || !inRoom()) return;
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
        markUi(tr("切换麦克风"));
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
        qApp->requestPermission(permission, this,
                                [this, room = roomGeneration_](const QPermission& response) {
                                    if (room != roomGeneration_) return;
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
        ++roomGeneration_;
        asked_ = false;
        microphonePending_ = false;
        resetMicrophoneAttempt();
        cameraPending_ = false;
        speakerRecovery_.stop();
        cardCapture_.clear();
        updateOverlay(false, {});
        showResumeControl(false);
    }

Q_SIGNALS:
    void encoderStalled();
    void stopSharingRequested();
    void resumeSharingRequested();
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
                                               "(Landroid/content/Context;Ljava/lang/String;)V",
                                               context.object(),
                                               QJniObject::fromString(message).object());
    }

    void refreshCallService() {
        if (QGuiApplication::applicationState() != Qt::ApplicationActive) return;
        auto context = QNativeInterface::QAndroidApplication::context();
        const auto hold = QJniObject::fromString(QStringLiteral("call"));
        if (context.isValid())
            QJniObject::callStaticMethod<jboolean>(
                "ratcast/engine/CallService", "hold",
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
            qApp->requestPermission(permission, this,
                                    [this, room = roomGeneration_](const QPermission&) {
                                        if (room != roomGeneration_ || !inRoom()) return;
                                        refreshCallService();
                                    });
    }

    ratcast::app::CallController& call_;
    quint64 roomGeneration_ = 0;
    bool asked_ = false;
    MobileCardCapture cardCapture_;
    QTimer microphoneWatch_;
    QTimer speakerRecovery_;
    QTimer uiPulse_;
    std::function<void()> recoverSpeaker_;
    quint64 microphoneAttempt_ = 0;
    bool microphonePending_ = false;
    bool microphoneStarting_ = false;
    bool cameraPending_ = false;
    bool quitting_ = false;
    RoomSession& room_;
    quint64 overlayEpoch_ = 0;
    QString chatReport_;
    QString overlayRoom_;
    bool screenAvailable_ = true;
};

namespace {
MobileActions* actionsForOverlay = nullptr;  // Accessed only on Qt's UI thread.
}

extern "C" JNIEXPORT void JNICALL Java_spectate_mobile_GameOverlay_sendChat(JNIEnv*, jclass,
                                                                            jstring room,
                                                                            jstring text,
                                                                            jlong request) {
    if (auto* app = QCoreApplication::instance()) {
        QMetaObject::invokeMethod(
            app,
            [code = QJniObject(room).toString(), body = QJniObject(text).toString(), request] {
                if (actionsForOverlay) actionsForOverlay->sendChat(code, body, request);
            },
            Qt::QueuedConnection);
    }
}

extern "C" JNIEXPORT void JNICALL Java_spectate_mobile_GameOverlay_command(JNIEnv*, jclass,
                                                                           jint action) {
    if (auto* app = QCoreApplication::instance())
        QMetaObject::invokeMethod(
            app,
            [action] {
                if (actionsForOverlay) actionsForOverlay->overlayCommand(action);
            },
            Qt::QueuedConnection);
}

extern "C" JNIEXPORT void JNICALL Java_spectate_mobile_GameOverlay_stroke(JNIEnv*, jclass,
                                                                          jstring points,
                                                                          jboolean point,
                                                                          jlong id) {
    if (auto* app = QCoreApplication::instance()) {
        const QString value = QJniObject(points).toString();
        QMetaObject::invokeMethod(
            app,
            [value, point, id] {
                if (actionsForOverlay) actionsForOverlay->overlayStroke(value, point, id);
            },
            Qt::QueuedConnection);
    }
}

extern "C" JNIEXPORT void JNICALL Java_spectate_mobile_ScreenEvents_readyChanged(JNIEnv*, jclass,
                                                                                 jboolean ready) {
    if (auto* app = QCoreApplication::instance())
        QMetaObject::invokeMethod(
            app,
            [ready] {
                if (actionsForOverlay) actionsForOverlay->setScreenAvailable(ready);
            },
            Qt::QueuedConnection);
}

int main(int argc, char* argv[]) {
    QGuiApplication app(argc, argv);
    ratcast::android::attach(QJniEnvironment::javaVM(),
                             QNativeInterface::QAndroidApplication::context().object());
    app.styleHints()->setColorScheme(Qt::ColorScheme::Dark);
    app.setOrganizationName(QStringLiteral("Bazaar Spectate"));
    app.setApplicationVersion(QStringLiteral(SPECTATE_ANDROID_VERSION));
    app.setApplicationName(QStringLiteral("Spectate Mobile"));
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    RoomSession room(QUrl(QStringLiteral(SPECTATE_ANDROID_ROOM_API)));
    QThread audioThread;
    auto* audioWorker = new QObject;
    audioWorker->moveToThread(&audioThread);
    QObject::connect(&audioThread, &QThread::finished, audioWorker, &QObject::deleteLater);
    audioThread.start();
    ratcast::app::CallController call;
    MobileActions actions(call, room);
    auto environment = ratcast::app::CallController::Environment::system();
    environment.ask_microphone = {};
    environment.ask_camera = {};
    environment.open_system_sound = {};  // Android cannot capture a system echo source in a call.
    environment.open_microphone = [audioWorker, &actions, format = environment.voice.microphone](
                                      const std::string&) -> std::unique_ptr<ratcast::AudioSource> {
        return std::make_unique<MobileMicrophone>(*audioWorker,
                                                  std::make_unique<MobileAudioRecord>(format),
                                                  actions.microphoneReporter());
    };
    environment.open_speaker =
        [audioWorker, &actions, open = std::move(environment.open_speaker)](
            const std::string& device) -> std::unique_ptr<ratcast::AudioOutput> {
        auto output = open(device);
        if (!output) return nullptr;
        auto speaker = std::make_unique<MobileSpeaker>(*audioWorker, std::move(output));
        actions.setSpeakerRecovery(speaker->recovery());
        return speaker;
    };
    environment.open_share = [audioWorker, tap = actions.cardCapture().sourceTap(),
                              open = std::move(environment.open_share)](
                                 const ratcast::ScreenShareConfig& config, std::stop_token stop) {
        auto sources = open(config, stop);
        if (sources && sources->pictures) sources->pictures = tap(std::move(sources->pictures));
        // AudioRecord.startRecording/stop may block a vendor driver. Reuse the
        // asynchronous source adapter without touching the microphone or its mute state.
        if (sources && sources->sound)
            sources->sound =
                std::make_unique<MobileMicrophone>(*audioWorker, std::move(sources->sound));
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
