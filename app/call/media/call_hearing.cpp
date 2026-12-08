#include "call_controller.h"

#include <algorithm>

namespace ratcast::app {

// ── How each member is heard ────────────────────────────────────────────────
//
// Kept in the settings as hearing/<id>/volume and hearing/<id>/muted, for
// the members not heard as they come.

QString CallController::hearing_key(const PeerId& peer) const {
    if (call_) {
        if (const std::optional<IdentityCard> card = call_->identity(peer))
            return QString::fromStdString(card->certificate.person.to_hex());
    }
    return QString::fromStdString(peer.to_hex());
}

double CallController::hearing_volume(const Hearing& hearing) const {
    return game_companion_ ? room_voice_volume_ : hearing.volume.value_or(1.0);
}

void CallController::setVolume(const QString& id, double volume) {
    const std::optional<PeerId> peer = PeerId::from_hex(id.toStdString());
    const QString key = peer ? hearing_key(*peer) : id;
    Hearing hearing = hearing_.value(key);
    volume = volume > 0.0 ? std::min(volume, kMaxVolume) : 0.0;  // NaN: 0
    if (volume == hearing_volume({}))
        hearing.volume.reset();
    else
        hearing.volume = volume;
    hear(key, hearing);
}

void CallController::setMutedHere(const QString& id, bool muted) {
    const std::optional<PeerId> peer = PeerId::from_hex(id.toStdString());
    const QString key = peer ? hearing_key(*peer) : id;
    Hearing hearing = hearing_.value(key);
    hearing.muted = muted;
    hear(key, hearing);
}

void CallController::load_hearing() {
    hearing_.clear();
    if (!environment_.settings) return;
    const std::unique_ptr<QSettings> settings = environment_.settings();
    settings->beginGroup(QStringLiteral("hearing"));
    for (const QString& id : settings->childGroups()) {
        if (!PeerId::from_hex(id.toStdString())) continue;
        Hearing hearing{.muted = settings->value(id + QStringLiteral("/muted")).toBool()};
        const QVariant stored = settings->value(id + QStringLiteral("/volume"));
        if (stored.isValid()) {
            const double volume = stored.toDouble();
            hearing.volume = volume > 0.0 ? std::min(volume, kMaxVolume) : 0.0;
        }
        hearing_[id] = hearing;
    }
}

void CallController::hear(const QString& id, Hearing hearing) {
    const std::optional<PeerId> peer = PeerId::from_hex(id.toStdString());
    if (game_companion_ || !peer || hearing == hearing_.value(id)) return;
    const bool as_they_come = hearing == Hearing{};
    if (as_they_come) {
        hearing_.remove(id);
    } else {
        hearing_[id] = hearing;
    }
    if (environment_.settings) {
        const std::unique_ptr<QSettings> settings = environment_.settings();
        const QString group = QStringLiteral("hearing/") + id;
        if (as_they_come) {
            settings->remove(group);
        } else {
            const QString volume_key = group + QStringLiteral("/volume");
            if (hearing.volume)
                settings->setValue(volume_key, *hearing.volume);
            else
                settings->remove(volume_key);
            settings->setValue(group + QStringLiteral("/muted"), hearing.muted);
        }
    }
    tell_hearing(id, hearing);
    update_members();
}

void CallController::tell_hearing(const QString& id, const Hearing& hearing) {
    const std::optional<PeerId> peer = PeerId::from_hex(id.toStdString());
    if (call_ && peer)
        call_->set_volume(*peer, hearing.muted ? 0.0f : float(hearing_volume(hearing)));
    // A person's: told to each of their members (update_members()).
}

}  // namespace ratcast::app
