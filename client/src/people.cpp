#include "ratcast/client/people.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <iterator>
#include <map>
#include <mutex>
#include <set>
#include <span>
#include <thread>
#include <tuple>

#include "book.h"
#include "bytes.h"
#include "people_protocol.h"
#include "people_state.h"
#include "ratcast/client/known_servers.h"

#include "librats/node/node.h"
#include "librats/subsystems/dht_discovery.h"
#include "librats/subsystems/hole_punch.h"
#include "librats/subsystems/port_mapping_service.h"
#include "librats/subsystems/relay.h"
#include "librats/subsystems/rendezvous.h"
#include "librats/util/logger.h"

namespace ratcast {
using namespace people_wire;

namespace {

using Steady = std::chrono::steady_clock;

constexpr std::string_view kChannel = "ratcast/people";
constexpr std::string_view kKeyFile = "person.key";
constexpr std::string_view kBookFile = "people.json";
constexpr std::string_view kHomeDir = "home";

/// A received ring stays visible long enough for the caller's missed notice.
constexpr auto kRingGrace = std::chrono::seconds(5);

}  // namespace

// ── People ──────────────────────────────────────────────────────────────────

People::State::State(PeopleConfig config_, PeopleHandlers handlers_, PersonKey key_, Book book_)
    : config(std::move(config_)),
      handlers(std::move(handlers_)),
      key(std::move(key_)),
      book(std::move(book_)),
      node(node_config(config)) {}

std::string People::State::home_dir(const PeopleConfig& config) {
    return config.data_dir.empty() ? std::string()
                                   : (std::filesystem::path(config.data_dir) / kHomeDir).string();
}

librats::NodeConfig People::State::node_config(const PeopleConfig& config) {
    librats::NodeConfig node;
    node.listen_port = config.port;
    node.bind_address = config.bind_address;
    node.data_dir = home_dir(config);
    node.protocol = config.protocol;
    node.enable_network_monitor = config.watch_network;
    return node;
}

std::filesystem::path People::State::file(std::string_view name) const {
    return std::filesystem::path(config.data_dir) / name;
}

void People::State::save() {
    if (config.data_dir.empty()) return;
    if (!save_book(file(kBookFile), book)) LOG_WARN("people", "what is known of people not kept");
}

void People::State::save_key() {
    if (config.data_dir.empty()) return;
    if (!key.save(file(kKeyFile))) LOG_WARN("people", "the person's key not kept");
}

std::vector<std::string> People::State::keys() const {
    // The person's own first: a server keeping fewer keeps those.
    std::vector<std::string> keys = {meeting_key(key.id(), book.link),
                                     meeting_key(key.id(), book.card_secret), devices_key(key)};
    if (pairing && Steady::now() < pairing->until)
        keys.push_back(meeting_key(key.id(), pairing->secret));
    if (joining) keys.push_back(meeting_key(joining->person, joining->secret));
    for (const auto& [person, request] : book.requests) {
        if (!request.incoming && !request.declined && !request.gone)
            keys.push_back(meeting_key(person, request.secret));
    }
    for (const auto& [group, entry] : book.groups) {
        if (meets(group, entry)) keys.push_back(group_key(group, entry.secret));
        // Met by those who have only the secret before its reset.
        if (!entry.left && entry.previous) keys.push_back(group_key(group, *entry.previous));
    }
    return keys;
}

std::vector<std::string> People::State::server_keys() const {
    std::vector<std::string> all = keys();
    for (const auto& [group, entry] : book.groups)
        if (!entry.left && entry.previous) all.push_back(reset_key(group, *entry.previous));
    const Secret own = presence_secret(key);
    all.push_back(presence_key(key.id(), own));
    all.push_back(ring_key(key.id(), own));
    if (in_room) all.push_back(in_room_key(key.id(), own));
    // While ringing a friend: where their devices are.
    if (ringing) {
        const auto it = book.friends.find(ringing->ring.person);
        if (it != book.friends.end() && !is_zero(it->second.presence))
            all.push_back(ring_key(ringing->ring.person, it->second.presence));
    }
    return all;
}

std::vector<std::string> People::State::watched() const {
    std::vector<std::string> out;
    for (const auto& [person, entry] : book.friends) {
        if (entry.removed || is_zero(entry.presence)) continue;
        out.push_back(presence_key(person, entry.presence));
        out.push_back(in_room_key(person, entry.presence));
    }
    for (const auto& [group, entry] : book.groups) {
        if (entry.left) continue;
        out.push_back(room_key(channel(entry.link(group))));
        out.push_back(reset_key(group, entry.secret));
    }
    return out;
}

Out People::State::grant() const {
    Out out(Kind::Grant);
    out.bytes(key.seed());
    out.text32(to_json(book));
    return out;
}

void People::State::update_keys() {
    if (pairing && Steady::now() >= pairing->until && !pairing->asking) pairing.reset();
    if (rendezvous) {
        rendezvous->set_keys(server_keys());
        rendezvous->set_watched(watched());
    }
    if (dht) dht->set_keys(keys());
}

void People::State::send_presence(const PeerId& peer) {
    Out out(Kind::Presence);
    out.bytes(presence_secret(key));
    send(peer, out);
}

void People::State::send_ring(const PeerId& peer, const Ring& ring) {
    Out out(Kind::Ring);
    out.bytes(ring.id);
    out.u16(ring.room.size());
    out.bytes(bytes_of(ring.room));
    if (!ring.group.empty()) out.text8(ring.group);
    send(peer, out);
}

void People::State::send_unring(const PeerId& peer, const RingId& id, Why why) {
    Out out(Kind::Unring);
    out.bytes(id);
    out.u8(uint8_t(why));
    send(peer, out);
}

void People::State::end_ringing(Why why, const std::optional<PeerId>& except) {
    if (!ringing) return;
    for (const PeerId& peer : met_of(ringing->ring.person))
        if (peer != except) send_unring(peer, ringing->ring.id, why);
    ringing.reset();
    update_keys();
}

bool People::State::online(const PersonId& person, const FriendEntry& entry) const {
    if (!met_of(person).empty()) return true;
    return rendezvous && !is_zero(entry.presence) &&
           rendezvous->registered(presence_key(person, entry.presence)) > 0;
}

void People::State::send(const PeerId& peer, const Out& out) {
    node.send(peer, kChannel, librats::ByteView(out.bytes().data(), out.bytes().size()));
}

Out People::State::hello() const {
    Out out(Kind::Hello);
    const std::vector<uint8_t> card = encode(card_for(node.local_id()));
    out.u16(card.size());
    out.bytes(card);
    out.text8(book.name);
    return out;
}

IdentityCard People::State::card_for(const PeerId& device) const {
    return IdentityCard{.certificate = certify(key, device), .request_secret = book.card_secret};
}

Out People::State::sync() const {
    Out out(Kind::Sync);
    out.text32(to_json(book));
    return out;
}

std::vector<PeerId> People::State::met_of(const PersonId& person) const {
    std::vector<PeerId> peers;
    for (const auto& [peer, who] : met)
        if (who.person == person) peers.push_back(peer);
    return peers;
}

void People::State::tell_own() {
    const Out out = sync();
    for (const PeerId& peer : met_of(key.id())) send(peer, out);
}

void People::State::tell_all_hello() {
    const Out out = hello();
    for (const auto& [peer, who] : met) send(peer, out);
}

void People::State::send_request(const PeerId& peer, const PersonId& person) {
    const auto it = book.requests.find(person);
    if (it == book.requests.end()) return;
    Out out(Kind::Request);
    out.u8(uint8_t(it->second.via));
    out.bytes(proof(it->second.secret, "ratcast request", node.local_id(), peer));
    send(peer, out);
}

void People::State::send_answer(const PeerId& peer, const PersonId& person) {
    Out out(Kind::Answer);
    const auto it = book.friends.find(person);
    const bool accepted = it != book.friends.end() && !it->second.removed;
    out.u8(accepted ? 1 : 0);
    if (accepted) out.bytes(it->second.shared);
    send(peer, out);
    if (accepted) send_presence(peer);
}

void People::State::befriend(const PersonId& person, const std::string& name,
                             const Shared& shared) {
    const uint64_t now = seconds_now();
    FriendEntry& entry = book.friends[person];
    entry.name = name.empty() ? entry.name : name;
    entry.shared = shared;
    entry.since = entry.removed || entry.since == 0 ? now : entry.since;
    entry.removed = false;
    entry.at = std::max(now, entry.at + 1);
    const auto request = book.requests.find(person);
    if (request != book.requests.end()) {
        request->second.gone = true;
        request->second.at = std::max(now, request->second.at + 1);
    }
}

bool People::State::friends_with(const PersonId& person) const {
    const auto it = book.friends.find(person);
    return it != book.friends.end() && !it->second.removed;
}

void People::State::expire(Steady::time_point now, After& after) {
    if (ringing && ringing->until <= now) {
        after.ended.emplace_back(ringing->ring, RingEnd::Missed);
        LOG_INFO("people", ringing->ring.person.tag() << " did not answer");
        end_ringing(Why::Missed);
    }
    for (auto it = incoming.begin(); it != incoming.end();) {
        if (it->second.until > now) {
            ++it;
            continue;
        }
        after.ended.emplace_back(it->second.ring, RingEnd::Missed);
        it = incoming.erase(it);
    }
}

std::optional<Steady::time_point> People::State::next_expiry() const {
    std::optional<Steady::time_point> next;
    if (ringing) next = ringing->until;
    for (const auto& [id, ring] : incoming)
        if (!next || ring.until < *next) next = ring.until;
    return next;
}

void People::State::keep_time() {
    std::unique_lock lock(mutex);
    while (!stopping) {
        After after;
        expire(Steady::now(), after);
        if (!after.ended.empty()) {
            lock.unlock();
            run(after);
            lock.lock();
            continue;
        }
        if (const auto next = next_expiry()) {
            wake.wait_until(lock, *next);
        } else {
            wake.wait(lock);
        }
    }
}

void People::State::delivered(const PersonId& person, After& after) {
    const auto it = book.requests.find(person);
    if (it == book.requests.end() || it->second.delivered) return;
    it->second.delivered = true;
    it->second.at = std::max(seconds_now(), it->second.at + 1);
    save();
    tell_own();
    after.changed = true;
}

void People::State::on_message(const PeerId& peer, std::span<const uint8_t> bytes, After& after) {
    In in(bytes);
    if (in.u8() != kVersion) return;
    const auto kind = Kind(in.u8());
    if (!in.ok()) return;
    if (kind == Kind::Hello) {
        const size_t size = in.u16();
        const std::span<const uint8_t> card_bytes = in.bytes(size);
        const std::string name = told_name(in.text(in.u8()));
        if (!in.ok()) return;
        const std::optional<IdentityCard> card = identity_of(card_bytes, peer);
        if (!card) return;
        on_hello(peer, card->certificate.person, name, after);
        return;
    }
    const auto who = met.find(peer);
    if (who == met.end()) return;  // nothing before its Hello
    const PersonId person = who->second.person;
    switch (kind) {
        case Kind::Request: {
            const auto via = Via(in.u8());
            const auto got = in.array<32>();
            if (!in.ok()) return;
            on_request(peer, person, via, got, after);
            return;
        }
        case Kind::Answer: {
            const bool accepted = in.u8() == 1;
            const Shared shared = accepted ? in.array<32>() : Shared{};
            if (!in.ok()) return;
            on_answer(peer, person, who->second.name, accepted, shared, after);
            return;
        }
        case Kind::Presence: {
            const Secret got = in.array<16>();
            if (!in.ok() || person == key.id() || is_zero(got)) return;
            const auto it = book.friends.find(person);
            if (it == book.friends.end() || it->second.removed || it->second.presence == got)
                return;
            it->second.presence = got;
            it->second.at = std::max(seconds_now(), it->second.at + 1);
            save();
            update_keys();
            tell_own();
            after.changed = true;
            return;
        }
        case Kind::Ring: {
            const RingId id = in.array<16>();
            const size_t size = in.u16();
            if (!in.ok() || size == 0 || size > kMostRoomLink) return;
            const std::string room = in.text(size);
            // A group's, after it (none from a version before).
            const std::string group = in.done() ? std::string() : told_name(in.text(in.u8()));
            if (!in.ok() || person == key.id() || !friends_with(person) || incoming.contains(id))
                return;
            const Ring ring{.id = id,
                            .person = person,
                            .name = book.friends[person].name,
                            .room = room,
                            .group = group,
                            .incoming = true};
            incoming[id] = Incoming{
                .ring = ring, .from = peer, .until = Steady::now() + config.ring_for + kRingGrace};
            wake.notify_all();
            LOG_INFO("people", person.tag() << " rings");
            after.rung.push_back(ring);
            return;
        }
        case Kind::Rung: {
            const RingId id = in.array<16>();
            const bool accepted = in.u8() == 1;
            if (!in.ok()) return;
            if (person == key.id()) {
                // Answered on another device of this person's.
                const auto it = incoming.find(id);
                if (it == incoming.end()) return;
                after.ended.emplace_back(it->second.ring, RingEnd::AnsweredElsewhere);
                incoming.erase(it);
                return;
            }
            if (!ringing || ringing->ring.id != id || ringing->ring.person != person) return;
            after.ended.emplace_back(ringing->ring,
                                     accepted ? RingEnd::Accepted : RingEnd::Declined);
            LOG_INFO("people", person.tag() << (accepted ? " answered" : " declined"));
            end_ringing(Why::AnsweredElsewhere, peer);
            return;
        }
        case Kind::Unring: {
            const RingId id = in.array<16>();
            const auto why = Why(in.u8());
            if (!in.ok()) return;
            const auto it = incoming.find(id);
            if (it == incoming.end() || it->second.ring.person != person) return;
            after.ended.emplace_back(it->second.ring, why == Why::Missed ? RingEnd::Missed
                                                      : why == Why::AnsweredElsewhere
                                                          ? RingEnd::AnsweredElsewhere
                                                          : RingEnd::Cancelled);
            incoming.erase(it);
            return;
        }
        case Kind::Group: receive_group(peer, person, in, after); return;
        case Kind::Rekey: receive_rekey(peer, person, in, after); return;
        case Kind::Here: receive_here(peer, person, in, after); return;
        case Kind::Pair: {
            const auto got = in.array<32>();
            const std::string name = told_name(in.text(in.u8()));
            if (!in.ok()) return;
            if (!pairing || Steady::now() >= pairing->until || pairing->asking) return;
            if (!same_secret(got, proof(pairing->secret, "ratcast pair", peer, node.local_id())))
                return;
            if (pairing->granted) {
                if (pairing->granted == peer) send(peer, grant());
                return;
            }
            pairing->asking = peer;
            LOG_INFO("people", "device " << peer.short_hex() << " asks to be this person");
            after.device_asks = name.empty() ? who->second.name : name;
            return;
        }
        case Kind::Grant: {
            const auto seed = in.array<32>();
            const size_t size = in.u32();
            if (!in.ok() || size > kMostBook) return;
            const std::string text = in.text(size);
            if (!in.ok() || !joining || person != joining->person) return;
            PersonKey granted = PersonKey::from_seed(seed);
            const std::optional<Book> theirs = book_from(text);
            if (granted.id() != joining->person || !theirs) return;
            key = std::move(granted);
            book = *theirs;
            joining.reset();
            save_key();
            save();
            update_keys();
            LOG_INFO("people", "this device is " << key.id().tag() << " now");
            tell_all_hello();
            after.joined = true;
            after.changed = true;
            return;
        }
        case Kind::Refuse:
            if (joining && person == joining->person) {
                joining.reset();
                after.joined = false;
            }
            return;
        case Kind::Sync: {
            const size_t size = in.u32();
            if (!in.ok() || size > kMostBook || person != key.id()) return;
            const std::string text = in.text(size);
            if (!in.ok()) return;
            const std::optional<Book> theirs = book_from(text);
            if (theirs && merge(book, *theirs)) {
                save();
                update_keys();  // friends, their presence, requests made there
                after.changed = true;
            }
            return;
        }
        default: return;
    }
}

void People::State::on_hello(const PeerId& peer, const PersonId& person, const std::string& name,
                             After& after) {
    const bool first = met_of(person).empty();
    met[peer] = Met{person, name};
    members_met.erase(peer);  // each says its part again
    if (person == key.id()) {
        // The device given the person has it: the link's work is done.
        if (pairing && pairing->granted == peer) {
            pairing.reset();
            update_keys();
        }
        send(peer, sync());
        return;
    }
    // Met, maybe, as a member of a group met for: the secret proven.
    for (const auto& [group, entry] : book.groups)
        if (meets(group, entry)) send_group(peer, group, false);
    if (friends_with(person)) {
        // A friend's device met: theirs, and ours, to be seen online by —
        // with the answer, which their side may still wait for: one lost
        // with a link that lost a race, after they asked as this side did.
        send_answer(peer, person);
        if (first) after.changed = true;
        // Met as it is rung (registered under its ring key, as this is).
        if (ringing && ringing->ring.person == person) send_ring(peer, ringing->ring);
    }
    // Names follow what friends and those asked say now.
    bool renamed = false;
    if (auto it = book.friends.find(person);
        it != book.friends.end() && !name.empty() && it->second.name != name) {
        it->second.name = name;
        renamed = true;
    }
    if (auto it = book.requests.find(person);
        it != book.requests.end() && !name.empty() && it->second.name != name) {
        it->second.name = name;
        renamed = true;
    }
    if (renamed) {
        save();
        after.changed = true;
    }
    const auto request = book.requests.find(person);
    if (request != book.requests.end() && !request->second.incoming && !request->second.declined &&
        !request->second.gone) {
        send_request(peer, person);
        delivered(person, after);
    }
    if (joining && joining->person == person) {
        Out out(Kind::Pair);
        out.bytes(proof(joining->secret, "ratcast pair", node.local_id(), peer));
        out.text8(config.device_name);
        send(peer, out);
    }
}

void People::State::on_request(const PeerId& peer, const PersonId& person, Via via,
                               const std::array<uint8_t, 32>& got, After& after) {
    if (person == key.id()) return;
    const Secret& secret = via == Via::Card ? book.card_secret : book.link;
    if (!same_secret(got, proof(secret, "ratcast request", peer, node.local_id()))) return;
    if (friends_with(person)) {
        send_answer(peer, person);
        return;
    }
    const uint64_t now = seconds_now();
    auto it = book.requests.find(person);
    if (it != book.requests.end() && !it->second.gone) {
        if (it->second.incoming) {
            if (it->second.declined) send_answer(peer, person);
            return;  // already asked
        }
        if (!it->second.declined) {
            // Both asked: friends, each side's shared secret the same in the
            // end — that of the one with the lower key (on_answer()).
            befriend(person, met[peer].name, random_bytes<32>());
            save();
            update_keys();
            send_answer(peer, person);
            tell_own();
            after.changed = true;
            after.friend_news.emplace_back(person, met[peer].name, FriendNews::Accepted);
            return;
        }
    }
    RequestEntry& entry = book.requests[person];
    entry = RequestEntry{
        .name = met[peer].name, .incoming = true, .made = now, .at = std::max(now, entry.at + 1)};
    LOG_INFO("people", person.tag() << " asks to be a friend");
    save();
    tell_own();
    after.changed = true;
    after.friend_news.emplace_back(person, entry.name, FriendNews::Asks);
}

void People::State::on_answer(const PeerId& peer, const PersonId& person, const std::string& name,
                              bool accepted, const Shared& shared, After& after) {
    const auto it = book.requests.find(person);
    const bool asked = it != book.requests.end() && !it->second.incoming && !it->second.gone;
    if (friends_with(person)) {
        if (accepted) send_presence(peer);
        // Both asked at once: the lower key's secret.
        if (accepted && person < key.id() && book.friends[person].shared != shared) {
            book.friends[person].shared = shared;
            book.friends[person].at = std::max(seconds_now(), book.friends[person].at + 1);
            save();
            tell_own();
        }
        return;
    }
    if (!asked) return;
    const std::string who = name.empty() ? it->second.name : name;
    if (accepted) {
        befriend(person, who, shared);
        send_presence(peer);  // a friend now: told what to watch
        LOG_INFO("people", person.tag() << " accepted");
        after.friend_news.emplace_back(person, who, FriendNews::Accepted);
    } else {
        // Each of their devices may say it: told once.
        if (!it->second.declined) after.friend_news.emplace_back(person, who, FriendNews::Declined);
        it->second.declined = true;
        it->second.at = std::max(seconds_now(), it->second.at + 1);
        LOG_INFO("people", person.tag() << " declined");
    }
    save();
    update_keys();
    tell_own();
    after.changed = true;
}

Result<void> People::State::ask(const PersonId& person, Via via, const Secret& secret,
                                std::string name) {
    if (person == key.id() || is_zero(secret)) return fail(Errc::InvalidArgument);
    if (friends_with(person)) return {};
    const uint64_t now = seconds_now();
    RequestEntry& entry = book.requests[person];
    if (entry.incoming && !entry.gone && !entry.declined) {
        // They asked first: this is accepting.
        befriend(person, entry.name, random_bytes<32>());
        for (const PeerId& peer : met_of(person)) send_answer(peer, person);
    } else {
        const std::vector<PeerId> met_now = met_of(person);
        entry = RequestEntry{.name = name.empty() ? entry.name : told_name(std::move(name)),
                             .incoming = false,
                             .via = via,
                             .secret = secret,
                             .made = now,
                             .at = std::max(now, entry.at + 1),
                             .delivered = !met_now.empty()};
        for (const PeerId& peer : met_now) send_request(peer, person);
    }
    save();
    update_keys();
    tell_own();
    return {};
}

void People::State::run(const After& after) {
    if (after.changed && handlers.changed) handlers.changed();
    if (after.device_asks && handlers.device_asks) handlers.device_asks(*after.device_asks);
    if (after.joined && handlers.joined) handlers.joined(*after.joined);
    if (handlers.rung)
        for (const Ring& ring : after.rung) handlers.rung(ring);
    if (handlers.ring_ended)
        for (const auto& [ring, end] : after.ended) handlers.ring_ended(ring, end);
    if (handlers.shares)
        for (const auto& [group, who] : after.shares) handlers.shares(group, who);
    if (handlers.friend_news)
        for (const auto& [person, name, news] : after.friend_news)
            handlers.friend_news(person, name, news);
}

Result<std::unique_ptr<People>> People::start(PeopleConfig config, PeopleHandlers handlers) {
    std::unique_ptr<People> people(new People(std::move(config), std::move(handlers)));
    if (!people->state_) return fail(Errc::Malformed);
    State& s = *people->state_;
    if (!s.node.start()) return fail(Errc::Unavailable);
    s.timer = std::thread([&s] { s.keep_time(); });
    LOG_INFO("people", "home node " << s.node.local_id().short_hex() << " up, " << s.key.id().tag()
                                    << ", " << s.book.friends.size() << " friend(s) known");
    return people;
}

People::People(PeopleConfig config, PeopleHandlers handlers) {
    // The person: kept, or new — one broken is never replaced.
    std::optional<PersonKey> key;
    if (config.data_dir.empty()) {
        key = PersonKey::generate();
    } else {
        Result<PersonKey> kept =
            PersonKey::load_or_create(std::filesystem::path(config.data_dir) / kKeyFile);
        if (!kept) {
            LOG_ERROR("people", "the person's key could not be read: " << to_string(kept.error()));
            return;
        }
        key = std::move(*kept);
    }
    std::optional<Book> book;
    if (!config.data_dir.empty()) {
        book = load_book(std::filesystem::path(config.data_dir) / kBookFile);
    }
    const bool fresh = !book;
    if (!book) book = Book::fresh(config.name);
    if (book->name.empty()) book->name = told_name(config.name);

    state_ = std::make_unique<State>(std::move(config), std::move(handlers), std::move(*key),
                                     std::move(*book));
    State& s = *state_;
    if (fresh) s.save();

    KnownServers known(
        s.config.known_servers_file.empty() && !s.config.data_dir.empty()
            ? (std::filesystem::path(s.config.data_dir) / KnownServers::kFile).string()
            : s.config.known_servers_file,
        s.config.built_in_servers);
    librats::Rendezvous::Config meeting;
    meeting.servers = s.config.servers;
    for (const librats::HostEndpoint& at : known.all())
        if (std::ranges::find(meeting.servers, at) == meeting.servers.end())
            meeting.servers.push_back(at);
    meeting.keys = s.server_keys();
    meeting.watched = s.watched();
    s.rendezvous = s.node.add_subsystem(std::make_unique<librats::Rendezvous>(meeting));
    // A friend came online or went, or into a room or out (friends() reads
    // the counts as they are); a group's room no longer empty, or empty: its
    // members there met for, to be told who they are, or no longer.
    s.rendezvous->on_watched([&s](const std::string&, size_t) {
        {
            std::lock_guard lock(s.mutex);
            s.update_keys();
        }
        if (s.handlers.changed) s.handlers.changed();
    });
    s.node.add_subsystem(std::make_unique<librats::HolePunch>());
    s.node.add_subsystem(std::make_unique<librats::Relay>());
    // And through the DHT, with no server, under the same keys — slower (a
    // search a round, every half minute), and two behind NATs that map a port
    // per peer never meet so (no relay).
    if (s.config.dht) {
        const bool internet = s.config.dht_bootstrap.empty();
        if (internet) s.node.add_subsystem(std::make_unique<librats::PortMappingService>());
        librats::DhtDiscovery::Config discovery;
        discovery.data_dir = State::home_dir(s.config);
        discovery.bind_address = s.config.bind_address;
        discovery.bootstrap_nodes = s.config.dht_bootstrap;
        discovery.discover_external_ip = internet;
        discovery.search_interval = s.config.dht_search_interval;
        auto dht = std::make_unique<librats::DhtDiscovery>(std::move(discovery));
        dht->set_keys(s.keys());
        s.dht = s.node.add_subsystem(std::move(dht));
    }

    s.node.on_peer_connected([&s](const librats::Peer& peer) {
        if (s.rendezvous->is_server(peer.id())) return;
        std::lock_guard lock(s.mutex);
        s.send(peer.id(), s.hello());
    });
    // What was said on a link that lost a race of two dialing at once may be
    // lost with it: said again (each Hello has the other say its part again).
    s.node.on_peer_rerouted([&s](const librats::Peer& peer) {
        if (s.rendezvous->is_server(peer.id())) return;
        std::lock_guard lock(s.mutex);
        s.send(peer.id(), s.hello());
    });
    s.node.on_peer_disconnected([&s](const PeerId& peer, librats::CloseReason) {
        bool gone = false;  // a friend's last device met here
        {
            std::lock_guard lock(s.mutex);
            if (const auto it = s.met.find(peer); it != s.met.end()) {
                const PersonId person = it->second.person;
                s.met.erase(it);
                gone = s.friends_with(person) && s.met_of(person).empty();
            }
            if (s.pairing && s.pairing->asking == peer) s.pairing->asking.reset();
            s.members_met.erase(peer);
            // Out of the rooms it was in, as far as is known here.
            for (auto it = s.here.begin(); it != s.here.end();) {
                gone = it->second.erase(peer) > 0 || gone;
                it = it->second.empty() ? s.here.erase(it) : std::next(it);
            }
        }
        if (gone && s.handlers.changed) s.handlers.changed();
    });
    s.node.on(kChannel, [&s](const librats::Peer& peer, librats::ByteView payload) {
        State::After after;
        {
            std::lock_guard lock(s.mutex);
            s.on_message(peer.id(), std::span(payload.data(), payload.size()), after);
        }
        s.run(after);
    });
}

People::~People() {
    if (!state_) return;
    State& s = *state_;
    {
        std::lock_guard lock(s.mutex);
        s.stopping = true;
    }
    s.wake.notify_all();
    if (s.timer.joinable()) s.timer.join();
    s.node.stop();
}

PersonId People::person() const {
    std::lock_guard lock(state_->mutex);
    return state_->key.id();
}

PersonKey People::key() const {
    std::lock_guard lock(state_->mutex);
    return state_->key;
}

IdentityCard People::card(const PeerId& device) const {
    std::lock_guard lock(state_->mutex);
    return state_->card_for(device);
}

std::string People::name() const {
    std::lock_guard lock(state_->mutex);
    return state_->book.name;
}

void People::set_name(std::string name) {
    State& s = *state_;
    std::lock_guard lock(s.mutex);
    name = told_name(std::move(name));
    if (name == s.book.name) return;
    s.book.name = std::move(name);
    s.book.name_at = std::max(seconds_now(), s.book.name_at + 1);
    s.save();
    s.tell_all_hello();
    s.tell_own();
}

PeerId People::home() const { return state_->node.local_id(); }

std::string People::home_dir() const { return State::home_dir(state_->config); }

std::string People::link() const {
    std::lock_guard lock(state_->mutex);
    return to_web_link(PersonLink{
        .kind = PersonLink::Kind::Friend, .person = state_->key.id(), .secret = state_->book.link});
}

void People::reset_link() {
    State& s = *state_;
    {
        std::lock_guard lock(s.mutex);
        s.book.link = random_bytes<16>();
        s.book.link_at = std::max(seconds_now(), s.book.link_at + 1);
        s.save();
        s.update_keys();
        s.tell_own();
    }
    if (s.handlers.changed) s.handlers.changed();
}

Result<void> People::add(std::string_view link) {
    const std::optional<PersonLink> parsed = parse_person_link(link);
    if (!parsed || parsed->kind != PersonLink::Kind::Friend) return fail(Errc::InvalidArgument);
    Result<void> asked;
    {
        std::lock_guard lock(state_->mutex);
        asked = state_->ask(parsed->person, Via::Link, parsed->secret, {});
    }
    if (asked && state_->handlers.changed) state_->handlers.changed();
    return asked;
}

Result<void> People::add(const IdentityCard& card, std::string name) {
    if (!is_valid(card.certificate)) return fail(Errc::InvalidArgument);
    Result<void> asked;
    {
        std::lock_guard lock(state_->mutex);
        asked =
            state_->ask(card.certificate.person, Via::Card, card.request_secret, std::move(name));
    }
    if (asked && state_->handlers.changed) state_->handlers.changed();
    return asked;
}

void People::accept(const PersonId& person) {
    State& s = *state_;
    {
        std::lock_guard lock(s.mutex);
        const auto it = s.book.requests.find(person);
        if (it == s.book.requests.end() || !it->second.incoming || it->second.gone) return;
        s.befriend(person, it->second.name, random_bytes<32>());
        for (const PeerId& peer : s.met_of(person)) s.send_answer(peer, person);
        s.save();
        s.tell_own();
    }
    if (s.handlers.changed) s.handlers.changed();
}

void People::decline(const PersonId& person) {
    State& s = *state_;
    {
        std::lock_guard lock(s.mutex);
        const auto it = s.book.requests.find(person);
        if (it == s.book.requests.end() || it->second.gone) return;
        const uint64_t now = seconds_now();
        if (it->second.incoming) {
            it->second.declined = true;
            for (const PeerId& peer : s.met_of(person)) s.send_answer(peer, person);
        } else {
            it->second.gone = true;  // taken back
        }
        it->second.at = std::max(now, it->second.at + 1);
        s.save();
        s.update_keys();
        s.tell_own();
    }
    if (s.handlers.changed) s.handlers.changed();
}

void People::remove(const PersonId& person) {
    State& s = *state_;
    {
        std::lock_guard lock(s.mutex);
        const auto it = s.book.friends.find(person);
        if (it == s.book.friends.end() || it->second.removed) return;
        it->second.removed = true;
        it->second.at = std::max(seconds_now(), it->second.at + 1);
        s.save();
        s.update_keys();  // no longer watched
        s.tell_own();
    }
    if (s.handlers.changed) s.handlers.changed();
}

void People::set_in_room(bool in_room, std::optional<GroupId> group) {
    State& s = *state_;
    std::lock_guard lock(s.mutex);
    if (!in_room) group.reset();
    if (s.in_room == in_room && s.room_group == group) return;
    const std::optional<GroupId> before = s.room_group;
    s.in_room = in_room;
    s.room_group = group;
    // The members met of the group's room left, and of the one entered.
    if (before && before != group) s.tell_here(*before);
    if (group && before != group) s.tell_here(*group);
    s.update_keys();  // met there by the group's members in it too
}

void People::set_sharing(bool sharing) {
    State& s = *state_;
    std::lock_guard lock(s.mutex);
    if (s.sharing == sharing) return;
    s.sharing = sharing;
    if (s.room_group) s.tell_here(*s.room_group);
}

Result<Ring> People::ring(const PersonId& person, std::string room) {
    State& s = *state_;
    std::lock_guard lock(s.mutex);
    const auto it = s.book.friends.find(person);
    // Found at the servers by their ring key, or met already (rung at once).
    if (it == s.book.friends.end() || it->second.removed ||
        (is_zero(it->second.presence) && s.met_of(person).empty()) || room.empty() ||
        room.size() > kMostRoomLink)
        return fail(Errc::InvalidArgument);
    s.end_ringing(Why::HungUp);  // one before
    // To a group's room: its name, for them to know what they join.
    std::string group;
    if (const std::optional<GroupLink> link = parse_group_link(room)) {
        if (const auto kept = s.book.groups.find(link->group); kept != s.book.groups.end())
            group = told_name(kept->second.log.name());
    }
    const Ring ring{.id = random_bytes<16>(),
                    .person = person,
                    .name = it->second.name,
                    .room = std::move(room),
                    .group = std::move(group)};
    s.ringing = State::Outgoing{.ring = ring, .until = Steady::now() + s.config.ring_for};
    s.update_keys();  // registered where their devices are rung
    for (const PeerId& peer : s.met_of(person)) s.send_ring(peer, ring);
    s.wake.notify_all();
    LOG_INFO("people", "ringing " << person.tag());
    return ring;
}

void People::hang_up() {
    State& s = *state_;
    std::lock_guard lock(s.mutex);
    s.end_ringing(Why::HungUp);
}

std::optional<Ring> People::ringing() const {
    std::lock_guard lock(state_->mutex);
    if (!state_->ringing) return std::nullopt;
    return state_->ringing->ring;
}

void People::answer(const std::array<uint8_t, 16>& id, bool accept) {
    State& s = *state_;
    std::lock_guard lock(s.mutex);
    const auto it = s.incoming.find(id);
    if (it == s.incoming.end()) return;
    Out out(Kind::Rung);
    out.bytes(id);
    out.u8(accept ? 1 : 0);
    // The caller, and this person's other devices, which stop ringing.
    s.send(it->second.from, out);
    for (const PeerId& peer : s.met_of(s.key.id())) s.send(peer, out);
    s.incoming.erase(it);
}

std::vector<Ring> People::rings() const {
    std::lock_guard lock(state_->mutex);
    std::vector<Ring> out;
    for (const auto& [id, ring] : state_->incoming) out.push_back(ring.ring);
    return out;
}

std::vector<Friend> People::friends() const {
    std::lock_guard lock(state_->mutex);
    std::vector<Friend> out;
    for (const auto& [person, entry] : state_->book.friends) {
        if (entry.removed) continue;
        const State& s = *state_;
        const bool in_room = s.rendezvous && !is_zero(entry.presence) &&
                             s.rendezvous->registered(in_room_key(person, entry.presence)) > 0;
        out.push_back(Friend{.person = person,
                             .name = entry.name,
                             .shared = entry.shared,
                             .since = entry.since,
                             .online = in_room || s.online(person, entry),
                             .in_room = in_room});
    }
    std::ranges::sort(out, [](const Friend& a, const Friend& b) { return a.name < b.name; });
    return out;
}

std::vector<FriendRequest> People::requests() const {
    std::lock_guard lock(state_->mutex);
    std::vector<FriendRequest> out;
    for (const auto& [person, entry] : state_->book.requests) {
        if (entry.gone || (entry.incoming && entry.declined)) continue;
        out.push_back(FriendRequest{.person = person,
                                    .name = entry.name,
                                    .incoming = entry.incoming,
                                    .declined = entry.declined,
                                    .delivered = entry.delivered,
                                    .made = entry.made});
    }
    std::ranges::sort(
        out, [](const FriendRequest& a, const FriendRequest& b) { return a.made > b.made; });
    return out;
}

bool People::is_friend(const PersonId& person) const {
    std::lock_guard lock(state_->mutex);
    return state_->friends_with(person);
}

std::string People::device_link() {
    State& s = *state_;
    std::lock_guard lock(s.mutex);
    s.pairing = State::Pairing{.secret = random_bytes<16>(),
                               .until = Steady::now() + s.config.device_link_for};
    s.update_keys();
    return to_web_link(PersonLink{
        .kind = PersonLink::Kind::Device, .person = s.key.id(), .secret = s.pairing->secret});
}

void People::cancel_device_link() {
    State& s = *state_;
    std::lock_guard lock(s.mutex);
    if (s.pairing && s.pairing->asking) {
        s.send(*s.pairing->asking, Out(Kind::Refuse));
    }
    s.pairing.reset();
    s.update_keys();
}

void People::allow_device(bool allowed) {
    State& s = *state_;
    std::lock_guard lock(s.mutex);
    if (!s.pairing || !s.pairing->asking) return;
    const PeerId device = *s.pairing->asking;
    if (allowed) {
        s.send(device, s.grant());
        LOG_INFO("people", "device " << device.short_hex() << " given the person");
        // Kept until it is met as the person, to be given again if it asks.
        s.pairing->asking.reset();
        s.pairing->granted = device;
        return;
    }
    s.send(device, Out(Kind::Refuse));
    s.pairing.reset();
    s.update_keys();
}

Result<void> People::join_as_device(std::string_view link) {
    const std::optional<PersonLink> parsed = parse_person_link(link);
    if (!parsed || parsed->kind != PersonLink::Kind::Device) return fail(Errc::InvalidArgument);
    State& s = *state_;
    std::lock_guard lock(s.mutex);
    if (parsed->person == s.key.id()) return fail(Errc::InvalidArgument);
    s.joining = parsed;
    s.update_keys();
    for (const PeerId& peer : s.met_of(parsed->person)) {
        Out out(Kind::Pair);
        out.bytes(proof(parsed->secret, "ratcast pair", s.node.local_id(), peer));
        out.text8(s.config.device_name);
        s.send(peer, out);
    }
    return {};
}

std::string People::backup() const {
    std::lock_guard lock(state_->mutex);
    return state_->key.to_text() + to_json(state_->book, true) + "\n";
}

Result<void> People::restore(std::string_view backup) {
    const std::optional<PersonKey> key = PersonKey::from_text(backup);
    if (!key) return fail(Errc::InvalidArgument);
    // What the person knew, after the key's two lines.
    std::optional<Book> theirs;
    size_t lines = 0;
    size_t at = 0;
    while (lines < 2 && at != std::string_view::npos) {
        at = backup.find('\n', at);
        if (at != std::string_view::npos) ++at;
        ++lines;
    }
    if (at != std::string_view::npos) theirs = book_from(backup.substr(at));
    State& s = *state_;
    {
        std::lock_guard lock(s.mutex);
        s.key = *key;
        if (theirs) {
            merge(*theirs, s.book);  // what this device knew too
            s.book = *theirs;
        }
        s.save_key();
        s.save();
        s.update_keys();
        s.tell_all_hello();
    }
    if (s.handlers.changed) s.handlers.changed();
    return {};
}

}  // namespace ratcast
