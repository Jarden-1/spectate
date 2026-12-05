#pragma once

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QObject>
#include <QSaveFile>
#include <QVariant>

// The game and companion exchange ordered commands and replace complete snapshots.
// Video is transported separately; neither side needs to wait for the other.
class GameChannel final : public QObject {
    Q_OBJECT
public:
    GameChannel(const QString& directory, QObject* parent) : QObject(parent), directory_(directory) {}

    Q_INVOKABLE QVariantList commands() {
        QVariantList commands;
        const auto files = directory_.entryList({QStringLiteral("command-*.json")},
                                                QDir::Files | QDir::NoSymLinks, QDir::Name);
        for (const QString& name : files) {
            if (commands.size() >= 32) break;
            QFile input(directory_.filePath(name));
            if (!input.open(QIODevice::ReadOnly)) continue;
            const auto request = input.size() <= 65536 ? QJsonDocument::fromJson(input.readAll())
                                                      : QJsonDocument{};
            input.close();
            if (!input.remove()) continue;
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

private:
    QDir directory_;
    QString last_;
};
