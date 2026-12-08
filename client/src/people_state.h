#pragma once

#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <map>
#include <mutex>
#include <span>
#include <thread>
#include <tuple>

#include "book.h"
#include "people_protocol.h"
#include "ratcast/client/people.h"

#include "librats/node/node.h"

namespace librats {
class DhtDiscovery;
class Rendezvous;
}  // namespace librats

namespace ratcast {

// Shared private state of People. Group and contact operations hold this
// same mutex. Dispatch collects notifications in After to run outside it.
struct People::State {
    using Steady = std::chrono::steady_clock;

    /// A device link made here.
    struct Pairing {
        Secret secret{};
        Steady::time_point until{};
        std::optional<PeerId> asking;  ///< the device that proved it, waiting for an answer
        /// The device given the person, until it is met as the person: asked
        /// again (the Grant lost with a link that lost a race), it is given
        /// again; nobody else is.
        std::optional<PeerId> granted;
    };
    /// What is known of a peer met: whose node it is, by its Hello.
    struct Met {
        PersonId person;
        std::string name;
    };

    State(PeopleConfig config_, PeopleHandlers handlers_, PersonKey key_, Book book_);

    static std::string home_dir(const PeopleConfig& config);

    static librats::NodeConfig node_config(const PeopleConfig& config);
    std::filesystem::path file(std::string_view name) const;

    // ── Under the lock ───────────────────────────────────────────────────────
    void save();
    void save_key();

    /// The keys met under: registered at servers, and in the DHT each both
    /// announced and searched, at both ends — the person's own and those of
    /// others alike. Two behind NATs get through only by dialing each other at
    /// once (each one's dial opening the way for the other's: L21), so each
    /// must find the other, not only the one that asks find the one asked.
    std::vector<std::string> keys() const;

    /// What is registered at servers: those, and the person's presence key —
    /// their room key too while in a room — last: a server that keeps fewer
    /// keys is an older one, which nobody watches at. Not in the DHT: it has
    /// nothing to watch with (L26), and a friend not met there is not seen.
    std::vector<std::string> server_keys() const;

    /// What is watched at servers: each friend's presence and room keys,
    /// each group's room, and whether its link was reset (reset_key()).
    std::vector<std::string> watched() const;

    // ── Groups ───────────────────────────────────────────────────────────────

    /// How many are in `group`'s room, as the servers tell.
    size_t present(const GroupId& group, const GroupEntry& entry) const;

    /// Whether someone with the group's next secret is registered under
    /// this one's reset key: its link was reset.
    bool was_reset(const GroupId& group, const GroupEntry& entry) const;

    /// Whether this device meets `group`'s members now: while in its room,
    /// knowing nothing of it yet (joined by its link, nobody met), while
    /// someone is there, to be told who, or while its link is seen reset, to
    /// be given the new one.
    bool meets(const GroupId& group, const GroupEntry& entry) const;

    /// Who is in `group`'s room as told here: each person once, by name.
    std::vector<Group::Here> here_in(const GroupId& group) const;
    Group group_of(const GroupId& id, const GroupEntry& entry) const;

    /// The proof of the group's secret to `peer`, and the log if `with_log`
    /// (else theirs asked for).
    void send_group(const PeerId& peer, const GroupId& group, bool with_log);

    /// The group's secret now and its log, to `peer`, one with the secret
    /// before its reset that the reset keeps.
    void send_rekey(const PeerId& peer, const GroupId& group);

    /// Who proved `group`'s secret, and who is in its room, forgotten: the
    /// secret is another.
    void forget_proofs(const GroupId& group);

    /// The group's log told to each of its members met: what changed here.
    void tell_members(const GroupId& group);

    /// Whether this device is in `group`'s room, and sharing there, to `peer`.
    void send_here(const PeerId& peer, const GroupId& group);

    /// The same to each of the group's members met: it changed.
    void tell_here(const GroupId& group);

    void update_keys();
    void send_presence(const PeerId& peer);
    void send_ring(const PeerId& peer, const Ring& ring);
    void send_unring(const PeerId& peer, const people_wire::RingId& id, people_wire::Why why);

    /// The ring made here ended: its friend's devices met told to stop (but
    /// `except`), the key it rang under no longer registered.
    void end_ringing(people_wire::Why why, const std::optional<PeerId>& except = std::nullopt);

    /// Whether `person`, a friend, is online: seen at a server, or met.
    bool online(const PersonId& person, const FriendEntry& entry) const;
    void send(const PeerId& peer, const people_wire::Out& out);
    people_wire::Out hello() const;
    IdentityCard card_for(const PeerId& device) const;
    people_wire::Out sync() const;
    std::vector<PeerId> met_of(const PersonId& person) const;

    /// Tell the person's other devices what is known now.
    void tell_own();
    void tell_all_hello();
    void send_request(const PeerId& peer, const PersonId& person);
    void send_answer(const PeerId& peer, const PersonId& person);
    void befriend(const PersonId& person, const std::string& name, const Shared& shared);
    bool friends_with(const PersonId& person) const;

    // ── What comes ───────────────────────────────────────────────────────────

    /// What a message asks of the user or the app, run after the lock.
    struct After {
        bool changed = false;
        std::optional<std::string> device_asks;
        std::optional<bool> joined;
        std::vector<Ring> rung;
        std::vector<std::pair<Ring, RingEnd>> ended;
        std::vector<std::pair<Group, Group::Here>> shares;
        std::vector<std::tuple<PersonId, std::string, FriendNews>> friend_news;
    };

    /// Rings past their time: missed. Under the lock.
    void expire(Steady::time_point now, After& after);

    /// When the next ring is past its time; none if none rings.
    std::optional<Steady::time_point> next_expiry() const;

    /// The timer's thread: rings missed as their time comes.
    void keep_time();

    /// An outgoing request told to a device of theirs (on a link, which
    /// carries it or is lost: then it is told again at the next Hello).
    void delivered(const PersonId& person, After& after);
    void on_message(const PeerId& peer, std::span<const uint8_t> bytes, After& after);
    void receive_group(const PeerId& peer, const PersonId& person, people_wire::In& in,
                       After& after);
    void receive_rekey(const PeerId& peer, const PersonId& person, people_wire::In& in,
                       After& after);
    void receive_here(const PeerId& peer, const PersonId& person, people_wire::In& in,
                      After& after);

    // Device pairing. The caller holds the same lock as contact and group operations.
    void append_pairing_keys(std::vector<std::string>& keys) const;
    void expire_device_link();
    void finish_device_pairing(const PeerId& peer);
    void device_pairing_disconnected(const PeerId& peer);
    void send_pair_request(const PeerId& peer, const PersonId& person);
    people_wire::Out grant() const;
    void receive_pair_request(const PeerId& peer, const std::string& known_name,
                              people_wire::In& in, After& after);
    void receive_pair_grant(const PersonId& person, people_wire::In& in, After& after);
    void receive_pair_refusal(const PersonId& person, After& after);

    void on_group(const PeerId& peer, const PersonId& person, const std::array<uint8_t, 32>& got,
                  std::span<const uint8_t> bytes, const std::vector<PersonId>& members,
                  After& after);

    /// A member with the group's secret now gives it, this device having the
    /// one before the reset: kept if the log says it is the group's.
    void on_rekey(const PeerId& peer, const PersonId& person, const std::array<uint8_t, 32>& got,
                  const Secret& secret, std::span<const uint8_t> bytes, After& after);

    /// A member met is in a group's room, or sharing there, or not.
    void on_here(const PeerId& peer, const PersonId& person, const GroupId& group,
                 people_wire::Where where, After& after);

    void on_hello(const PeerId& peer, const PersonId& person, const std::string& name,
                  After& after);

    void on_request(const PeerId& peer, const PersonId& person, Via via,
                    const std::array<uint8_t, 32>& got, After& after);

    void on_answer(const PeerId& peer, const PersonId& person, const std::string& name,
                   bool accepted, const Shared& shared, After& after);

    /// Ask `person` to be a friend with a secret of theirs; whether anything
    /// changed. Under the lock.
    Result<void> ask(const PersonId& person, Via via, const Secret& secret, std::string name);
    void run(const After& after);

    PeopleConfig config;
    PeopleHandlers handlers;
    mutable std::mutex mutex;
    PersonKey key;
    Book book;
    std::map<PeerId, Met> met;
    std::optional<Pairing> pairing;
    std::optional<PersonLink> joining;
    bool in_room = false;               ///< this device, as set_in_room() says
    std::optional<GroupId> room_group;  ///< the group whose room it is in
    bool sharing = false;               ///< there, as set_sharing() says
    /// Peers met that proved a group's secret, and whether this side told
    /// them its log since they said Hello.
    std::map<PeerId, std::map<GroupId, bool>> members_met;
    /// Of those, the ones that said they are in a group's room: sharing there
    /// or not.
    std::map<GroupId, std::map<PeerId, bool>> here;
    /// The ring this device makes, until it is answered or missed.
    struct Outgoing {
        Ring ring;
        Steady::time_point until;
    };
    std::optional<Outgoing> ringing;
    /// Friends' rings, unanswered: each from the device that rang.
    struct Incoming {
        Ring ring;
        PeerId from;
        Steady::time_point until;
    };
    std::map<people_wire::RingId, Incoming> incoming;
    std::condition_variable wake;  ///< the timer's: a ring's time changed
    bool stopping = false;
    std::thread timer;
    librats::Node node;
    librats::Rendezvous* rendezvous = nullptr;
    librats::DhtDiscovery* dht = nullptr;
};

}  // namespace ratcast
