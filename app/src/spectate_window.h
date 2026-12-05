#pragma once

#include <QString>

class QGuiApplication;
class QQmlApplicationEngine;

namespace ratcast::app {
class LinkOpener;

struct SpectateWindowOptions {
    QString game_window;
    QString game_session;
    QString practice_room;
    QString practice_channel;
    int practice_slot = 0;
};

int run_spectate_window(QGuiApplication& app, QQmlApplicationEngine& engine, LinkOpener& links,
                        const SpectateWindowOptions& options);

}  // namespace ratcast::app
