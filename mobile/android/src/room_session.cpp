#include "room_session.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSettings>
#include <QTimer>
#include <QUuid>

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
    if (error == QStringLiteral("reserved_nickname")) return QObject::tr("这个昵称不可用，请换一个。");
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
        auto* reply = network()->post(request(path), QJsonDocument(body).toJson(QJsonDocument::Compact));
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
            Q_EMIT roomOpened(openedCode, link, host,
                              request(path_ + QStringLiteral("/annotations")).url(), token_);
        });
    }

    void bindPeer(const QString& peer) {
        if (token_.isEmpty() || !peerId.match(peer).hasMatch()) return;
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
            : path_ + QStringLiteral("/members/") + peer_ + QStringLiteral("/nickname");
        const QJsonObject body{{QStringLiteral("name"), name}};
        auto* reply = network()->post(request(path, token), QJsonDocument(body).toJson(QJsonDocument::Compact));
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
            const bool accepted = token.isEmpty() ? result.value(QStringLiteral("ok")).toBool()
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
    void roomOpened(const QString& code, const QString& link, bool host,
                    const QUrl& annotationsUrl, const QString& token);
    void requestFailed(const QString& message);
    void peersChanged(const QStringList& peers);
    void membershipLost(const QString& message);
    void nicknameFinished(const QString& name, const QString& error);
    void closed();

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

    void reset() {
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
            if (ids.contains(peer_)) Q_EMIT peersChanged(ids);
        });
    }

    QUrl service_;
    QString key_;
    QString joinCode_;
    QString joinAttempt_;
    QString path_;
    QString token_;
    QString peer_;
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
    thread_.start();
}

RoomSession::~RoomSession() {
    QMetaObject::invokeMethod(worker_, &RoomWorker::close, Qt::BlockingQueuedConnection);
    thread_.quit();
    thread_.wait();
}

void RoomSession::open(const QString& code) {
    QMetaObject::invokeMethod(worker_, [worker = worker_, code] { worker->open(code); });
}

void RoomSession::bindPeer(const QString& peer) {
    QMetaObject::invokeMethod(worker_, [worker = worker_, peer] { worker->bindPeer(peer); });
}

void RoomSession::saveNickname(const QString& input) {
    QMetaObject::invokeMethod(worker_, [worker = worker_, input] { worker->saveNickname(input); });
}

void RoomSession::close() {
    QMetaObject::invokeMethod(worker_, &RoomWorker::close);
}

#include "room_session.moc"
