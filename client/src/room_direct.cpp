#include "room_direct.h"

#include <algorithm>
#include <string>

#include "librats/node/node.h"
#include "librats/subsystems/port_mapping_service.h"
#include "librats/util/logger.h"
#include "librats/util/network_utils.h"

namespace ratcast {
namespace {

using librats::Address;
using librats::TransportKind;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

constexpr std::string_view kChannel = "spectate/direct/v1";
constexpr size_t kMaxEndpoints = 4;
constexpr size_t kMaxMessage = kMaxEndpoints * 64;
constexpr auto kRetry = 8s;

bool usable(const Address& address) {
    if (!address.is_valid() || !librats::network_utils::is_public_ip(address.ip)) return false;
    // IPv6 global unicast only. In particular, no IPv4-mapped addresses or link-local scope.
    return address.ip.is_v4() || (address.ip.bytes().data()[0] & 0xe0) == 0x20;
}

}  // namespace

std::vector<RoomEndpoint> decode_room_endpoints(std::string_view message) {
    if (message.empty() || message.size() > kMaxMessage) return {};
    std::vector<RoomEndpoint> endpoints;
    for (size_t count = 0; !message.empty(); ++count) {
        if (count == kMaxEndpoints) return {};
        const size_t newline = message.find('\n');
        if (newline == std::string_view::npos) return {};
        const std::string_view line = message.substr(0, newline);
        message.remove_prefix(newline + 1);
        if (line.size() < 4 || line[1] != ' ' || (line[0] != 'u' && line[0] != 't')) return {};
        const auto address = Address::parse(line.substr(2));
        if (!address || !usable(*address)) return {};
        const RoomEndpoint endpoint{*address,
                                    line[0] == 'u' ? TransportKind::Udp : TransportKind::Tcp};
        if (std::ranges::find(endpoints, endpoint) == endpoints.end())
            endpoints.push_back(endpoint);
    }
    return endpoints;
}

RoomDirect::RoomDirect(librats::Node& node, const librats::PortMappingService& mapping)
    : node_(node), mapping_(mapping) {
    node_.on(kChannel, [this](const librats::Peer& peer, librats::ByteView bytes) {
        if (bytes.empty() || bytes.size() > kMaxMessage) return;
        received(peer, {reinterpret_cast<const char*>(bytes.data()), bytes.size()});
    });
}

std::vector<RoomEndpoint> RoomDirect::local_endpoints() const {
    std::vector<RoomEndpoint> endpoints;
    using librats::PortMapProtocol;
    for (const auto protocol : {PortMapProtocol::UDP, PortMapProtocol::TCP}) {
        const auto mapped = mapping_.mapped_public_address(protocol);
        if (!mapped) continue;
        const auto ip = librats::IpAddress::parse(mapped->first);
        if (!ip || !ip->is_v4()) continue;
        const Address address{*ip, mapped->second};
        if (usable(address))
            endpoints.push_back({address, protocol == PortMapProtocol::UDP ? TransportKind::Udp
                                                                           : TransportKind::Tcp});
    }
    if (!(node_.transports() & librats::PeerTransportUdp)) return endpoints;
    for (const auto& text : librats::network_utils::get_local_interface_addresses()) {
        if (endpoints.size() == kMaxEndpoints) break;
        const auto ip = librats::IpAddress::parse(text);
        if (!ip || !ip->is_v6()) continue;
        const RoomEndpoint endpoint{{*ip, node_.listen_port()}, TransportKind::Udp};
        if (usable(endpoint.address) && std::ranges::find(endpoints, endpoint) == endpoints.end())
            endpoints.push_back(endpoint);
    }
    return endpoints;
}

void RoomDirect::update_members(const std::vector<librats::PeerId>& members) {
    const auto peers = node_.peers();
    const auto now = Clock::now();
    std::vector<librats::PeerId> recipients;
    {
        std::lock_guard lock(mutex_);
        std::erase_if(members_, [&](const auto& entry) {
            return std::ranges::find(members, entry.first) == members.end();
        });
        for (const auto& peer : members) members_.try_emplace(peer);
        for (const auto& peer : peers) {
            const auto member = members_.find(peer.id);
            if (member == members_.end()) continue;
            const bool relayed = peer.transport == TransportKind::Relay;
            std::string_view path = relayed ? "relay" : "direct";
            if (!relayed && peer.endpoint) {
                path = peer.endpoint->ip.is_v6() ? "direct IPv6" : "direct IPv4";
            }
            if (path != member->second.path) {
                member->second.path = path;
                LOG_INFO("direct", "Room peer " << peer.id.short_hex() << " path " << path);
            }
            if (!relayed || now < member->second.next_send) continue;
            member->second.next_send = now + kRetry;
            recipients.push_back(peer.id);
        }
    }
    if (recipients.empty()) return;
    std::string message;
    for (const auto& endpoint : local_endpoints()) {
        message += endpoint.transport == TransportKind::Udp ? "u " : "t ";
        message += endpoint.address.to_string();
        message += '\n';
    }
    if (message.empty()) return;
    const librats::ByteView payload(reinterpret_cast<const uint8_t*>(message.data()),
                                    message.size());
    for (const auto& peer : recipients) {
        if (node_.peer_writable(peer)) node_.send(peer, kChannel, payload);
    }
}

void RoomDirect::received(const librats::Peer& peer, std::string_view message) {
    const auto info = peer.info();
    if (!info || info->transport != TransportKind::Relay) return;
    const auto endpoints = decode_room_endpoints(message);
    if (endpoints.empty()) return;
    const auto now = Clock::now();
    std::lock_guard lock(mutex_);
    const auto member = members_.find(peer.id());
    if (member == members_.end() || now < member->second.next_dial) return;
    member->second.next_dial = now + kRetry;
    for (const auto& endpoint : endpoints) {
        const auto profile = endpoint.transport == TransportKind::Udp
                                 ? librats::DialProfile::punch()
                                 : librats::DialProfile{};
        if (node_.dial_direct(endpoint.address, endpoint.transport, profile)) {
            LOG_DEBUG("direct", "Trying room peer "
                                    << peer.id().short_hex() << " over "
                                    << (endpoint.address.ip.is_v6() ? "IPv6" : "IPv4"));
        }
    }
}

}  // namespace ratcast
