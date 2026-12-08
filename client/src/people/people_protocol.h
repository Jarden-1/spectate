#pragma once

#include <array>
#include <span>
#include <string>
#include <string_view>

#include "book.h"
#include "bytes.h"
#include "ratcast/client/people.h"

namespace ratcast::people_wire {

using RingId = std::array<uint8_t, 16>;

// ── The wire ────────────────────────────────────────────────────────────────
//
// On the home node's channel, each message: u8 version, u8 kind, then
//   Hello    u16 card length + IdentityCard, u8 name length + name
//   Request  u8 via (0 the person's link, 1 their card's secret), 32-byte proof
//   Answer   u8 accepted, [32-byte shared secret]
//   Pair     32-byte proof, u8 name length + the device's name
//   Grant    32-byte seed, u32 length + the book (JSON)
//   Refuse
//   Sync     u32 length + the book (JSON)
//   Presence 16-byte secret: the sender's person's presence secret, to a friend
//   Ring     16-byte id, u16 length + the room's link: a friend rings; and,
//            a group's room, u8 length + the group's name
//   Rung     16-byte id, u8 accepted: a ring answered — to the caller, and to
//            the answering person's other devices
//   Unring   16-byte id, u8 why (0 hung up, 1 missed, 2 answered elsewhere)
//   Group    32-byte proof, u32 length + the group's log (group.h; none: the
//            sender asks for the receiver's); and u16 count + the members
//            known, a 32-byte person key each (none from a version before)
//   Here     32-byte group id, u8 where (0 not in its room, 1 in it, 2 sharing
//            there): to a member met that proved the group's secret, once it
//            did, and again as it changes
//   Rekey    32-byte proof of the secret the receiver has, 16-byte secret, u32
//            length + the log: the link was reset, the receiver one it keeps
// A proof is the MAC of what it proves under the secret: "ratcast request",
// "ratcast pair", "ratcast group" or "ratcast rekey", the sender's peer id,
// the receiver's — a group's under its secret, the group found by it.

inline constexpr uint8_t kVersion = 1;
enum class Kind : uint8_t {
    Hello = 1,
    Request,
    Answer,
    Pair,
    Grant,
    Refuse,
    Sync,
    Presence,
    Ring,
    Rung,
    Unring,
    Group,
    Here,
    Rekey
};
enum class Why : uint8_t { HungUp = 0, Missed = 1, AnsweredElsewhere = 2 };
enum class Where : uint8_t { Out = 0, In = 1, Sharing = 2 };

/// The longest room link a ring carries.
inline constexpr size_t kMostRoomLink = 4096;
inline constexpr size_t kMostBook = 1 << 20;
/// The most members one Group message tells of.
inline constexpr size_t kMostMembersTold = 1024;

/// A message: its version and kind, then what the kind says.
class Out : public ByteWriter {
public:
    explicit Out(Kind kind) {
        u8(kVersion);
        u8(uint8_t(kind));
    }
};
using In = ByteReader;

std::array<uint8_t, 32> proof(std::span<const uint8_t> secret, std::string_view what,
                              const PeerId& from, const PeerId& to);
std::string meeting_key(const PersonId& person, std::span<const uint8_t> secret);
std::string devices_key(const PersonKey& key);
Secret presence_secret(const PersonKey& key);
std::string presence_key(const PersonId& person, const Secret& secret);
std::string in_room_key(const PersonId& person, const Secret& secret);
std::string ring_key(const PersonId& person, const Secret& secret);
std::string group_key(const GroupId& group, const Secret& secret);
std::string reset_key(const GroupId& group, const Secret& secret);

}  // namespace ratcast::people_wire
