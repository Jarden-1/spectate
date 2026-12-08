#include "ratcast/session/media_session.h"

#include <mutex>
#include <shared_mutex>

#include "wire/control_codec.h"

namespace ratcast {

Result<void> MediaSession::set_presence(const Presence& presence) {
    if (!is_valid(presence)) return fail(Errc::InvalidArgument);
    const Buffer message = wire::encode_control(wire::PresenceUpdate{presence});
    std::lock_guard lock(presence_mutex_);
    presence_ = presence;
    for (const PeerId& peer : connected_peers()) network_.send_reliable(peer, message);
    return {};
}

std::optional<Presence> MediaSession::presence(const PeerId& peer) const {
    std::shared_lock lock(mutex_);
    const auto it = presences_.find(peer);
    if (it == presences_.end()) return std::nullopt;
    return it->second;
}

void MediaSession::on_presence(const PeerId& peer, Presence presence) {
    {
        std::unique_lock lock(mutex_);
        if (!peers_.contains(peer)) return;  // gone while it was on its way
        presences_[peer] = presence;
    }
    if (handlers_.presence_changed) handlers_.presence_changed(peer, presence);
}

}  // namespace ratcast
