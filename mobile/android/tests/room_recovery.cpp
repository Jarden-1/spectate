#include "room_session.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSettings>
#include <QTimer>
#include <cstdlib>
#include <iostream>

// Separate processes exercise the persisted host state. The fake peer
// stands in for librats, which owns identity.key on a device.
int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    if (args.size() != 5) return 1;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, args[2]);
    app.setOrganizationName("spectate-test");
    app.setApplicationName(args[3]);
    const auto step = args[4];
    RoomSession session{QUrl(args[1])};
    const QString peer(64, u'1');
    QObject::connect(&session, &RoomSession::requestFailed, &app,
                     [&](const QString&) { app.exit(step == "closed" ? 0 : 2); });
    QObject::connect(&session, &RoomSession::roomOpened, &app,
                     [&](const QString& code, const QString&, bool host, const QUrl&,
                         const QString&, const QString& directory, bool restored) {
                         if (!host || restored != (step == "resume") || step == "closed")
                             std::abort();
                         if (!restored) {
                             QDir().mkpath(directory);
                             QFile key(directory + "/identity.key");
                             if (!key.open(QIODevice::WriteOnly) || key.write("test") != 4)
                                 std::abort();
                         }
                         std::cout << code.toStdString() << std::endl;
                         session.bindPeer(peer);
                     });
    bool bound = false;
    QObject::connect(&session, &RoomSession::peersChanged, &app, [&](const QStringList&) {
        if (step == "create") {
            QSettings().sync();
            std::_Exit(0);  // simulate process loss without DELETE
        }
        if (!bound) {
            bound = true;
            session.wake();
            return;
        }
        QVariantMap card{{"id", "test"},
                         {"name", "旅行代理人"},
                         {"details", "出售探险券"},
                         {"tier", 0},
                         {"rect", QVariantList{.1, .2, .3, .4}}};
        for (int frame : {980, 990, 1000}) session.sendCards({card}, frame);
        QTimer::singleShot(850, &app, [&] { session.close(); });
    });
    QObject::connect(&session, &RoomSession::closed, &app, &QCoreApplication::quit);
    QTimer::singleShot(6000, &app, [&] { app.exit(3); });
    if (step == "create")
        session.open({});
    else
        session.restoreHost();
    return app.exec();
}
