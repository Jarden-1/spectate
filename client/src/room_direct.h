#pragma once

#include <chrono>
#include <map>
#include <mutex>
#include <string_view>
#include <vector>

#include "librats/core/address.h"
#include "librats/core/types.h"
#include "librats/peer/peer_id.h"

namespace librats {
class Node;
class Peer;
class PortMappingService;
}  // namespace librats

namespace ratcast {

struct RoomEndpoint {
    librats::Address address;
    librats::TransportKind transport;

    bool operator==(const RoomEndpoint&) const = default;
};

/// Public numeric candidates only. A malformed or oversized message is ignored in full.
std::vector<RoomEndpoint> decode_room_endpoints(std::string_view message);

/// Supplements server rendezvous when a direct link has not yet been established.
/// The application channel is encrypted, and only admitted room members may use it.
class RoomDirect {
public:
    RoomDirect(librats::Node& node, const librats::PortMappingService& mapping);
    void update_members(const std::vector<librats::PeerId>& members);

private:
    void received(const librats::Peer& peer, std::string_view message);
    std::vector<RoomEndpoint> local_endpoints() const;

    struct Member {
        std::chrono::steady_clock::time_point next_send;
        std::chrono::steady_clock::time_point next_dial;
        std::string_view path;
    };

    librats::Node& node_;
    const librats::PortMappingService& mapping_;
    std::mutex mutex_;
    std::map<librats::PeerId, Member> members_;
};

}  // namespace ratcast
