#pragma once

#include <QString>
#include <QVariantMap>

class QQmlEngine;

QVariantMap register_local_card_art(QQmlEngine& engine, const QString& directory);
QVariantMap native_card_art(const QString& directory);
