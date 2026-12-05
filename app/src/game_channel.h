#pragma once

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QVariant>

// The game and companion exchange ordered commands and replace complete snapshots.
// Video is transported separately; neither side needs to wait for the other.
class GameChannel final : public QObject {
    Q_OBJECT
public:
    GameChannel(const QString& directory, QObject* parent)
        : QObject(parent), directory_(directory) {}

    Q_INVOKABLE QVariantList commands() {
        QVariantList commands;
        const auto files = directory_.entryList({QStringLiteral("command-*.json")},
                                                QDir::Files | QDir::NoSymLinks, QDir::Name);
        constexpr qsizetype maxCommandBytes = 64 * 1024;
        constexpr qsizetype maxBatch = 32;
        for (const QString& name : files) {
            if (commands.size() >= maxBatch) break;
            QFile input(directory_.filePath(name));
            if (!input.open(QIODevice::ReadOnly)) continue;
            const auto bytes = input.read(maxCommandBytes + 1);
            const bool complete = input.error() == QFileDevice::NoError;
            input.close();
            if (!complete) break;
            if (!input.remove()) continue;
            const auto request =
                bytes.size() <= maxCommandBytes ? QJsonDocument::fromJson(bytes) : QJsonDocument{};
            if (request.isObject()) commands.push_back(request.toVariant());
        }
        return commands;
    }

    Q_INVOKABLE void publish(const QString& snapshot) {
        if (snapshot == last_) return;
        QSaveFile file(directory_.filePath(QStringLiteral("state.json")));
        const QByteArray data = snapshot.toUtf8();
        if (file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit())
            last_ = snapshot;
    }

    Q_INVOKABLE void requestPortraits(const QVariantList& ids) {
        static const QRegularExpression guid(QStringLiteral("\\A[0-9a-f]{32}\\z"));
        QJsonArray keys;
        for (const auto& id : ids) {
            if (keys.size() >= 21) break;
            const auto key = id.toString();
            if (guid.match(key).hasMatch() && !keys.contains(key)) keys.append(key);
        }
        if (keys.isEmpty()) return;
        QSaveFile file(directory_.filePath(QStringLiteral("portraits.json")));
        const auto data = QJsonDocument(keys).toJson(QJsonDocument::Compact);
        if (file.open(QIODevice::WriteOnly) && file.write(data) == data.size()) file.commit();
    }

private:
    QDir directory_;
    QString last_;
};
