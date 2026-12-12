#pragma once

#include <QObject>
#include <QStringList>
#include <QThread>
#include <QUrl>
#include <QVariantList>

class RoomWorker;

class RoomSession final : public QObject {
    Q_OBJECT

public:
    explicit RoomSession(QUrl service);
    ~RoomSession() override;

    Q_INVOKABLE void restoreHost();
    Q_INVOKABLE void wake();
    Q_INVOKABLE void sendCards(const QVariantList& cards, double frame);
    QString cardReport() const { return cardReport_; }
    Q_INVOKABLE void open(const QString& code);
    Q_INVOKABLE void bindPeer(const QString& peer);
    Q_INVOKABLE void saveNickname(const QString& input);
    Q_INVOKABLE void close();

Q_SIGNALS:
    void roomOpened(const QString& code, const QString& link, bool host, const QUrl& annotationsUrl,
                    const QString& token, const QString& directory, bool restored);
    void requestFailed(const QString& message);
    void peersChanged(const QStringList& peers);
    void membershipLost(const QString& message);
    void nicknameFinished(const QString& name, const QString& error);
    void closed();

private:
    QString cardReport_;
    QThread thread_;
    RoomWorker* worker_;
};
