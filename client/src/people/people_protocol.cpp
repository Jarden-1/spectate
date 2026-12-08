#include "people_protocol.h"

#include <algorithm>
#include <utility>
#include <vector>

#include "key_link.h"

namespace ratcast {
namespace people_wire {

std::array<uint8_t, 32> proof(std::span<const uint8_t> secret, std::string_view what,
                              const PeerId& from, const PeerId& to) {
    std::vector<uint8_t> message(what.begin(), what.end());
    message.insert(message.end(), from.bytes().begin(), from.bytes().end());
    message.insert(message.end(), to.bytes().begin(), to.bytes().end());
    return mac(secret, message);
}

/// The key a person is met under by whoever has `secret` of theirs.
std::string meeting_key(const PersonId& person, std::span<const uint8_t> secret) {
    return "ratcast/0/meet/" + to_hex(mac(secret, person.key));
}

/// The key a person's devices meet each other under: of their key's secret.
std::string devices_key(const PersonKey& key) {
    constexpr std::string_view what = "ratcast devices";
    return "ratcast/0/devices/" + to_hex(mac(key.seed(), bytes_of(what)));
}

/// The secret a person is seen online by, told to friends: of their key's, the
/// same on each of their devices.
Secret presence_secret(const PersonKey& key) {
    constexpr std::string_view what = "ratcast presence";
    const auto full = mac(key.seed(), bytes_of(what));
    Secret out{};
    std::copy_n(full.begin(), out.size(), out.begin());
    return out;
}

/// The key a person's devices are registered under, for friends to watch;
/// and the one they are under while in a room.
std::string presence_key(const PersonId& person, const Secret& secret) {
    return "ratcast/0/online/" + to_hex(mac(secret, person.key));
}
std::string in_room_key(const PersonId& person, const Secret& secret) {
    return "ratcast/0/in-room/" + to_hex(mac(secret, person.key));
}
/// The key a person's devices are rung under: a caller registered there
/// while it rings is introduced to them, and nobody watching is misled.
std::string ring_key(const PersonId& person, const Secret& secret) {
    return "ratcast/0/ring/" + to_hex(mac(secret, person.key));
}

/// The key a group's members' home nodes meet under, to catch each other up:
/// of its secret, as its rooms' are.
std::string group_key(const GroupId& group, const Secret& secret) {
    return "ratcast/0/group/" + to_hex(mac(secret, group.key));
}
/// The key those who have a group's new secret are registered under, at the
/// servers, of the one before its reset: whoever has only that one, watching
/// it, sees that someone is there to meet under it.
std::string reset_key(const GroupId& group, const Secret& secret) {
    ByteWriter message;
    message.bytes(bytes_of("ratcast group reset"));
    message.bytes(group.key);
    return "ratcast/0/group-reset/" + to_hex(mac(secret, message.bytes()));
}

}  // namespace people_wire

namespace {

/// The links' kinds (key_link.h): a friend's, a device's.
constexpr std::string_view kFriendKind = "u";
constexpr std::string_view kDeviceKind = "d";

}  // namespace

// ── Links ───────────────────────────────────────────────────────────────────

std::optional<PersonLink> parse_person_link(std::string_view link) {
    for (const auto& [kind, as] : {std::pair{kFriendKind, PersonLink::Kind::Friend},
                                   std::pair{kDeviceKind, PersonLink::Kind::Device}}) {
        if (const std::optional<key_link::KeyAndSecret> parsed = key_link::parse(link, kind))
            return PersonLink{
                .kind = as, .person = PersonId{parsed->key}, .secret = parsed->secret};
    }
    return std::nullopt;
}

namespace {
std::string_view kind_of(const PersonLink& link) {
    return link.kind == PersonLink::Kind::Friend ? kFriendKind : kDeviceKind;
}
}  // namespace

std::string to_web_link(const PersonLink& link) {
    return key_link::web(kind_of(link), link.person.key, link.secret);
}

std::string to_string(const PersonLink& link) {
    return key_link::rats(kind_of(link), link.person.key, link.secret);
}

}  // namespace ratcast
