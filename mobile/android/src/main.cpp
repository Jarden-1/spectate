#include "build_config.h"
#include "room_session.h"

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QVariant>

int main(int argc, char* argv[]) {
    QGuiApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("Bazaar Spectate"));
    app.setApplicationName(QStringLiteral("Spectate Mobile"));
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    RoomSession room(QUrl(QStringLiteral(SPECTATE_ANDROID_ROOM_API)));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("roomSession"), QVariant::fromValue(&room)}});
    engine.loadFromModule(QStringLiteral("Spectate.Mobile"), QStringLiteral("Main"));
    return engine.rootObjects().isEmpty() ? 1 : app.exec();
}
