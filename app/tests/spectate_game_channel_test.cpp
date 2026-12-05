#include "../src/game_channel.h"

#include <gtest/gtest.h>
#include <QJsonObject>
#include <QTemporaryDir>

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
