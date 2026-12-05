#include "../src/game_channel.h"

#include <gtest/gtest.h>
#include <QFileInfo>
#include <QJsonObject>
#include <QTemporaryDir>

namespace {

bool writeFile(const QDir& directory, const QString& name, const QByteArray& bytes) {
    QFile file(directory.filePath(name));
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.flush();
}

}  // namespace

TEST(SpectateGameChannel, ReadsCommandsInOrderWithinTheBatchAndByteLimits) {
    QTemporaryDir temporary;
    ASSERT_TRUE(temporary.isValid());
    const QDir directory(temporary.path());
    GameChannel channel(temporary.path(), nullptr);
    const QByteArray command = R"({"action":"visibleCards","value":"数据"})";
    const auto padding = QByteArray(64 * 1024 - command.size(), ' ');
    const auto fileName = [](int id) {
        return QStringLiteral("command-%1.json").arg(id, 2, 10, QLatin1Char('0'));
    };
    ASSERT_TRUE(writeFile(directory, fileName(0), "{"));
    ASSERT_TRUE(writeFile(directory, fileName(1), command + padding + ' '));
    ASSERT_TRUE(writeFile(directory, fileName(2), command + padding));
    ASSERT_TRUE(writeFile(directory, QStringLiteral("command-00.json.pending"), command));
    for (int index = 35; index >= 3; --index) {
        ASSERT_TRUE(
            writeFile(directory, fileName(index),
                      R"({"action":"sequence","value":)" + QByteArray::number(index) + '}'));
    }
    const auto first = channel.commands();
    ASSERT_EQ(first.size(), 32);
    EXPECT_EQ(first.front().toMap().value(QStringLiteral("action")).toString(),
              QStringLiteral("visibleCards"));
    for (qsizetype index = 1; index < first.size(); ++index)
        EXPECT_EQ(first[index].toMap().value(QStringLiteral("value")).toInt(), index + 2);
    const auto second = channel.commands();
    ASSERT_EQ(second.size(), 2);
    EXPECT_EQ(second[0].toMap().value(QStringLiteral("value")).toInt(), 34);
    EXPECT_EQ(second[1].toMap().value(QStringLiteral("value")).toInt(), 35);
    EXPECT_TRUE(channel.commands().isEmpty());
    EXPECT_TRUE(directory.exists(QStringLiteral("command-00.json.pending")));
}

TEST(SpectateGameChannel, RetriesTheSameSnapshotAfterAWriteFailure) {
    QTemporaryDir temporary;
    ASSERT_TRUE(temporary.isValid());
    const QDir directory(temporary.path());
    const auto state = QStringLiteral("state.json");
    const auto snapshot = QStringLiteral("{\"status\":\"恢复\"}");
    ASSERT_TRUE(directory.mkdir(state));
    GameChannel channel(temporary.path(), nullptr);
    channel.publish(snapshot);
    ASSERT_TRUE(QFileInfo(directory.filePath(state)).isDir());
    ASSERT_TRUE(directory.rmdir(state));
    channel.publish(snapshot);
    QFile saved(directory.filePath(state));
    ASSERT_TRUE(saved.open(QIODevice::ReadOnly));
    EXPECT_EQ(QString::fromUtf8(saved.readAll()), snapshot);
}

TEST(SpectateGameChannel, PublishesCompleteCurrentAndLegacySnapshots) {
    QFile fixture(QStringLiteral(SPECTATE_WIRE_FIXTURE));
    ASSERT_TRUE(fixture.open(QIODevice::ReadOnly));
    const auto snapshots = QJsonDocument::fromJson(fixture.readAll()).object();
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("state.json"));
    GameChannel channel(directory.path(), nullptr);

    for (const auto& key : {QStringLiteral("legacyState"), QStringLiteral("state")}) {
        const auto expected = snapshots.value(key).toObject();
        ASSERT_FALSE(expected.isEmpty());
        channel.publish(QString::fromUtf8(QJsonDocument(expected).toJson(QJsonDocument::Compact)));

        QFile saved(path);
        ASSERT_TRUE(saved.open(QIODevice::ReadOnly));
        EXPECT_TRUE(QJsonDocument::fromJson(saved.readAll()).object() == expected);
    }
}
