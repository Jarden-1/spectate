#include "room_session.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QUuid>

#include <algorithm>
#include <utility>

namespace {

const QRegularExpression roomCode(QStringLiteral("^[23456789ABCDEFGHJKLMNPQRSTUVWXYZ]{8}$"));
const QRegularExpression peerId(QStringLiteral("^[a-f0-9]{64}$"));

QString clientKey() {
    QSettings settings;
    const QString saved = settings.value(QStringLiteral("rooms/clientKey")).toString();
    static const QRegularExpression validKey(QStringLiteral("^[a-f0-9]{32}$"));
    if (validKey.match(saved).hasMatch()) return saved;
    const QString key = QUuid::createUuid().toString(QUuid::Id128);
    settings.setValue(QStringLiteral("rooms/clientKey"), key);
    return key;
}

QString openError(int status, const QJsonObject& body) {
    if (status == 404) return QObject::tr("找不到房间，或者房主已退出。");
    if (status == 426) return QObject::tr("房间服务要求更新客户端。");
    if (status == 429) return QObject::tr("操作太频繁，请稍后重试。");
    const QString error = body.value(QStringLiteral("error")).toString();
    if (error == QStringLiteral("full")) return QObject::tr("房间已满。");
    if (error == QStringLiteral("removed")) return QObject::tr("你已被移出该房间。");
    if (error == QStringLiteral("already_joined")) return QObject::tr("你已在该房间，请稍后重试。");
    return QObject::tr("无法连接房间服务，请检查网络后重试。");
}

int statusOf(QNetworkReply* reply) {
    return reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
}

QJsonObject readJson(QNetworkReply* reply) {
    return QJsonDocument::fromJson(reply->readAll()).object();
}

QString nicknameError(int status, const QJsonObject& body) {
    const QString error = body.value(QStringLiteral("error")).toString();
    if (error == QStringLiteral("reserved_nickname"))
        return QObject::tr("这个昵称不可用，请换一个。");
    if (error == QStringLiteral("invalid_nickname")) return QObject::tr("昵称格式无效，请换一个。");
    if (status == 403 || status == 404) return QObject::tr("房间状态已变化，请重试。");
    return QObject::tr("保存昵称失败，请检查网络后重试。");
}

}  // namespace

// Lease requests run independently of the window's event loop while the user plays.
class RoomWorker final : public QObject {
    Q_OBJECT

public:
    RoomWorker(QUrl service, QString key) : service_(std::move(service)), key_(std::move(key)) {}

    void restoreHost() {
        if (closing_ || pending_ || !token_.isEmpty()) return;
        QSettings saved;
        saved.beginGroup(QStringLiteral("rooms/recovery"));
        const auto code = saved.value("code").toString();
        const auto now = QDateTime::currentMSecsSinceEpoch();
        const auto at = saved.value("at").toLongLong();
        const auto peer = saved.value("peer").toString();
        // An old timestamp only rules out stale recovery. The server alone
        // decides if the token and peer still own this lease.
        if (at > now || at < now - 35000 || !roomCode.match(code).hasMatch() ||
            !peerId.match(peer).hasMatch() || saved.value("service").toUrl() != service_ ||
            !QFile::exists(hostDir() + "/identity.key") ||
            saved.value("token").toString().isEmpty() || saved.value("link").toString().isEmpty()) {
            forgetHost();
            Q_EMIT requestFailed({});
            return;
        }
        host_ = restoring_ = true;
        path_ = "/rooms/" + code;
        token_ = saved.value("token").toString();
        link_ = saved.value("link").toString();
        peer_ = peer;
        poll();
    }

    // The Qt Quick animation clock can pause while the game owns the
    // display. Drive host uploads on the lease worker, independently of
    // rendering and of the long poll for other members' laser strokes.
    void sendCards(const QVariantList& cards, double frame) {
        if (!host_ || restoring_ || peer_.isEmpty() || frame <= 0) return;
        QJsonObject packet{{"kind", "cards"},
                           {"frame", qint64(frame)},
                           {"cards", QJsonArray::fromVariantList(cards)}};
        queuedCards_ = QJsonDocument(packet).toJson(QJsonDocument::Compact);
        if (queuedCards_.size() > 65536) {
            queuedCards_.clear();
            Q_EMIT cardStatus(tr("卡片超出发送上限"));
            return;
        }
        cardRetries_ = 0;
        flushCards();
    }

    void wake() {
        if (!host_ || !lease_ || !lease_->isActive() || restoring_) return;
        // A suspended socket may still be waiting on the old network.
        if (auto* reply = std::exchange(pending_, nullptr)) reply->abort();
        network()->clearConnectionCache();
        poll();
    }

    void open(const QString& input) {
        if (closing_ || pending_ || !token_.isEmpty()) return;
        const QString code = input.trimmed().toUpper();
        const bool host = code.isEmpty();
        if (!host && !roomCode.match(code).hasMatch()) {
            Q_EMIT requestFailed(tr("请输入 8 位房间码。"));
            return;
        }

        QJsonObject body{{QStringLiteral("clientKey"), key_}};
        if (host) {
            body.insert(QStringLiteral("limit"), 4);
            joinCode_.clear();
            joinAttempt_.clear();
        } else {
            if (code != joinCode_) {
                joinCode_ = code;
                joinAttempt_ = QUuid::createUuid().toString(QUuid::Id128);
            }
            body.insert(QStringLiteral("joinAttempt"), joinAttempt_);
        }

        const QString path = host ? QStringLiteral("/rooms")
                                  : QStringLiteral("/rooms/") + code + QStringLiteral("/join");
        auto* reply =
            network()->post(request(path), QJsonDocument(body).toJson(QJsonDocument::Compact));
        pending_ = reply;
        connect(reply, &QNetworkReply::finished, this, [this, reply, host, code] {
            reply->deleteLater();
            if (pending_ != reply) return;
            pending_ = nullptr;
            const int status = statusOf(reply);
            const QJsonObject body = readJson(reply);
            if (status >= 400 && status < 500 && status != 408 && status != 429) {
                joinCode_.clear();
                joinAttempt_.clear();
            }
            if (status != (host ? 201 : 200)) {
                Q_EMIT requestFailed(openError(status, body));
                return;
            }

            const QString openedCode = host ? body.value(QStringLiteral("code")).toString() : code;
            const QString link = body.value(QStringLiteral("link")).toString();
            const QString token = body.value(QStringLiteral("token")).toString();
            if (link.isEmpty() || token.isEmpty() || !roomCode.match(openedCode).hasMatch()) {
                Q_EMIT requestFailed(tr("房间服务返回了无效数据。"));
                return;
            }
            joinCode_.clear();
            joinAttempt_.clear();
            path_ = QStringLiteral("/rooms/") + openedCode;
            host_ = host;
            token_ = token;
            if (host_) {
                forgetHost();
                link_ = link;
            }
            Q_EMIT roomOpened(openedCode, link, host,
                              request(path_ + QStringLiteral("/annotations")).url(), token_,
                              host ? hostDir() : QString{}, false);
        });
    }

    void bindPeer(const QString& peer) {
        if (token_.isEmpty() || !peerId.match(peer).hasMatch()) return;
        if (!peer_.isEmpty() && peer != peer_) {
            reset();
            Q_EMIT membershipLost(tr("房间身份已变化，无法恢复共享。"));
            return;
        }
        peer_ = peer;
        if (!lease_) {
            lease_ = new QTimer(this);
            lease_->setInterval(4000);
            connect(lease_, &QTimer::timeout, this, &RoomWorker::poll);
        }
        lease_->start();
        poll();
    }

    void saveNickname(const QString& input) {
        if (nicknameReply_) return;
        const QString name = input.trimmed();
        if (name.isEmpty() || name.size() > 32) {
            Q_EMIT nicknameFinished({}, tr("请输入 1 到 32 个字符的昵称。"));
            return;
        }
        const QString token = token_;
        if (closing_ || (!token.isEmpty() && peer_.isEmpty())) {
            Q_EMIT nicknameFinished({}, tr("房间正在连接或退出，请稍后重试。"));
            return;
        }
        const QString path = token.isEmpty() ? QStringLiteral("/nicknames/check")
                                             : path_ + QStringLiteral("/members/") + peer_ +
                                                   QStringLiteral("/nickname");
        const QJsonObject body{{QStringLiteral("name"), name}};
        auto* reply = network()->post(request(path, token),
                                      QJsonDocument(body).toJson(QJsonDocument::Compact));
        nicknameReply_ = reply;
        connect(reply, &QNetworkReply::finished, this, [this, reply, token, name] {
            reply->deleteLater();
            nicknameReply_ = nullptr;
            if (!token.isEmpty() && token != token_) {
                Q_EMIT nicknameFinished({}, tr("房间已结束，请重试。"));
                return;
            }
            const int status = statusOf(reply);
            const QJsonObject result = readJson(reply);
            const bool accepted = token.isEmpty()
                                      ? result.value(QStringLiteral("ok")).toBool()
                                      : result.value(QStringLiteral("nicknames")).isObject();
            if (status == 200 && accepted)
                Q_EMIT nicknameFinished(name, {});
            else
                Q_EMIT nicknameFinished({}, nicknameError(status, result));
        });
    }

    void close() {
        if (closing_) return;
        const QString token = token_;
        const QString path = host_ ? path_ : path_ + QStringLiteral("/session");
        reset();
        if (token.isEmpty()) {
            Q_EMIT closed();
            return;
        }
        closing_ = true;
        auto* reply = network()->deleteResource(request(path, token));
        connect(reply, &QNetworkReply::finished, this, [this, reply] {
            reply->deleteLater();
            closing_ = false;
            Q_EMIT closed();
        });
    }

Q_SIGNALS:
    void roomOpened(const QString& code, const QString& link, bool host, const QUrl& annotationsUrl,
                    const QString& token, const QString& directory, bool restored);
    void requestFailed(const QString& message);
    void peersChanged(const QStringList& peers);
    void membershipLost(const QString& message);
    void nicknameFinished(const QString& name, const QString& error);
    void closed();
    void cardStatus(const QString& report);

private:
    QNetworkAccessManager* network() {
        if (!network_) network_ = new QNetworkAccessManager(this);
        return network_;
    }

    QNetworkRequest request(const QString& path, const QString& token = {}) const {
        QUrl url = service_;
        QString base = url.path();
        while (base.endsWith(u'/')) base.chop(1);
        url.setPath(base + path);
        QNetworkRequest request(url);
        request.setTransferTimeout(5000);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                             QNetworkRequest::ManualRedirectPolicy);
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        if (!token.isEmpty()) request.setRawHeader("Authorization", "Bearer " + token.toUtf8());
        return request;
    }

    void flushCards() {
        if (cardReply_ || queuedCards_.isEmpty() || cardDelay_) return;
        if (lastPost_.isValid() && lastPost_.elapsed() < 205) {
            delayCards(int(205 - lastPost_.elapsed()));
            return;
        }
        lastPost_.start();
        const QByteArray packet = std::exchange(queuedCards_, {});
        auto req = request(path_ + "/annotations", token_);
        req.setTransferTimeout(1600);
        cardReply_ = network()->post(req, packet);
        connect(cardReply_, &QNetworkReply::finished, this, [this, reply = cardReply_, packet] {
            reply->deleteLater();
            if (reply != cardReply_) return;
            cardReply_ = nullptr;
            const int status = statusOf(reply);
            const bool retry = !status || status == 429 || status >= 500;
            if (queuedCards_.isEmpty() && retry && cardRetries_++ == 0) queuedCards_ = packet;
            Q_EMIT cardStatus(tr("卡片上传 HTTP %1").arg(status));
            if (retry && !queuedCards_.isEmpty()) {
                delayCards(220);
            } else
                flushCards();
        });
    }

    void delayCards(int ms) {
        cardDelay_ = new QTimer(this);
        cardDelay_->setSingleShot(true);
        connect(cardDelay_, &QTimer::timeout, this, [this] {
            std::exchange(cardDelay_, nullptr)->deleteLater();
            flushCards();
        });
        cardDelay_->start(std::max(1, ms));
    }

    static QString hostDir() {
        return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/host-lease";
    }

    static void forgetHost() {
        QSettings().remove(QStringLiteral("rooms/recovery"));
        QFile::remove(hostDir() + "/identity.key");
    }

    void rememberHost() {
        QSettings saved;
        saved.beginGroup(QStringLiteral("rooms/recovery"));
        saved.setValue("service", service_);
        saved.setValue("code", path_.mid(7));
        saved.setValue("peer", peer_);
        saved.setValue("token", token_);
        saved.setValue("link", link_);
        saved.setValue("at", QDateTime::currentMSecsSinceEpoch());
    }

    void reset() {
        if (auto* reply = std::exchange(cardReply_, nullptr)) reply->abort();
        delete std::exchange(cardDelay_, nullptr);
        queuedCards_.clear();
        lastPost_.invalidate();
        Q_EMIT cardStatus({});
        if (host_) forgetHost();
        link_.clear();
        restoring_ = host_ = false;
        retriedRestore_ = false;
        if (lease_) lease_->stop();
        if (auto* reply = std::exchange(pending_, nullptr)) reply->abort();
        token_.clear();
        path_.clear();
        peer_.clear();
    }

    void poll() {
        if (pending_ || token_.isEmpty() || peer_.isEmpty()) return;
        const QJsonObject body{{QStringLiteral("peer"), peer_}};
        auto* reply = network()->post(request(path_ + QStringLiteral("/session"), token_),
                                      QJsonDocument(body).toJson(QJsonDocument::Compact));
        pending_ = reply;
        connect(reply, &QNetworkReply::finished, this, [this, reply] {
            reply->deleteLater();
            if (pending_ != reply) return;
            pending_ = nullptr;
            const int status = statusOf(reply);
            if (restoring_) {
                if ((!status || status >= 500 || status == 429) && !retriedRestore_) {
                    retriedRestore_ = true;
                    network()->clearConnectionCache();
                    QTimer::singleShot(350, this, [this] {
                        if (restoring_) poll();
                    });
                    return;
                }
                restoring_ = false;
                if (status == 200 && readJson(reply).value("peers").toArray().contains(peer_)) {
                    rememberHost();
                    Q_EMIT roomOpened(path_.mid(7), link_, true,
                                      request(path_ + "/annotations").url(), token_, hostDir(),
                                      true);
                } else {
                    reset();
                    Q_EMIT requestFailed(tr("上次共享已中断，无法恢复原房间。"));
                }
                return;
            }
            if (status == 403 || status == 404 || status == 409) {
                reset();
                Q_EMIT membershipLost(tr("房间已结束或成员资格已失效，请重新加入。"));
                return;
            }
            if (status != 200) return;
            const QJsonValue value = readJson(reply).value(QStringLiteral("peers"));
            if (!value.isArray()) return;
            const QJsonArray peers = value.toArray();
            if (peers.size() > 4) return;
            QStringList ids;
            for (const auto& peer : peers) {
                const QString id = peer.toString();
                if (!peerId.match(id).hasMatch()) return;
                ids.append(id);
            }
            if (ids.contains(peer_)) {
                if (host_) rememberHost();
                Q_EMIT peersChanged(ids);
            }
        });
    }

    QUrl service_;
    QString key_;
    QString joinCode_;
    QString joinAttempt_;
    QString path_;
    QString token_;
    QString peer_;
    QElapsedTimer lastPost_;
    QByteArray queuedCards_;
    QNetworkReply* cardReply_ = nullptr;
    QTimer* cardDelay_ = nullptr;
    int cardRetries_ = 0;
    QString link_;
    bool restoring_ = false;
    bool retriedRestore_ = false;
    bool host_ = false;
    bool closing_ = false;
    QNetworkAccessManager* network_ = nullptr;
    QNetworkReply* pending_ = nullptr;
    QNetworkReply* nicknameReply_ = nullptr;
    QTimer* lease_ = nullptr;
};

RoomSession::RoomSession(QUrl service) : worker_(new RoomWorker(std::move(service), clientKey())) {
    worker_->moveToThread(&thread_);
    connect(&thread_, &QThread::finished, worker_, &QObject::deleteLater);
    connect(worker_, &RoomWorker::roomOpened, this, &RoomSession::roomOpened);
    connect(worker_, &RoomWorker::requestFailed, this, &RoomSession::requestFailed);
    connect(worker_, &RoomWorker::peersChanged, this, &RoomSession::peersChanged);
    connect(worker_, &RoomWorker::membershipLost, this, &RoomSession::membershipLost);
    connect(worker_, &RoomWorker::nicknameFinished, this, &RoomSession::nicknameFinished);
    connect(worker_, &RoomWorker::closed, this, &RoomSession::closed);
    connect(worker_, &RoomWorker::cardStatus, this,
            [this](const QString& report) { cardReport_ = report; });
    thread_.start();
}

RoomSession::~RoomSession() {
    QMetaObject::invokeMethod(worker_, &RoomWorker::close, Qt::BlockingQueuedConnection);
    thread_.quit();
    thread_.wait();
}

void RoomSession::restoreHost() { QMetaObject::invokeMethod(worker_, &RoomWorker::restoreHost); }

void RoomSession::sendCards(const QVariantList& cards, double frame) {
    QMetaObject::invokeMethod(
        worker_, [worker = worker_, cards, frame] { worker->sendCards(cards, frame); });
}

void RoomSession::wake() { QMetaObject::invokeMethod(worker_, &RoomWorker::wake); }

void RoomSession::open(const QString& code) {
    QMetaObject::invokeMethod(worker_, [worker = worker_, code] { worker->open(code); });
}

void RoomSession::bindPeer(const QString& peer) {
    QMetaObject::invokeMethod(worker_, [worker = worker_, peer] { worker->bindPeer(peer); });
}

void RoomSession::saveNickname(const QString& input) {
    QMetaObject::invokeMethod(worker_, [worker = worker_, input] { worker->saveNickname(input); });
}

void RoomSession::close() { QMetaObject::invokeMethod(worker_, &RoomWorker::close); }

#include "room_session.moc"
