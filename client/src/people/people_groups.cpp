#include "people_state.h"

#include <algorithm>
#include <set>
#include <tuple>

#include "bytes.h"

#include "librats/subsystems/rendezvous.h"
#include "librats/util/logger.h"

namespace ratcast {
using namespace people_wire;

size_t People::State::present(const GroupId& group, const GroupEntry& entry) const {
    return rendezvous ? rendezvous->registered(room_key(channel(entry.link(group)))) : 0;
}

bool People::State::was_reset(const GroupId& group, const GroupEntry& entry) const {
    return rendezvous && rendezvous->registered(reset_key(group, entry.secret)) > 0;
}

bool People::State::meets(const GroupId& group, const GroupEntry& entry) const {
    return !entry.left && (room_group == group || entry.log.empty() || present(group, entry) > 0 ||
                           was_reset(group, entry));
}

std::vector<Group::Here> People::State::here_in(const GroupId& group) const {
    std::vector<Group::Here> out;
    const auto told = here.find(group);
    if (told == here.end()) return out;
    for (const auto& [peer, shares] : told->second) {
        const auto who = met.find(peer);
        if (who == met.end()) continue;
        const auto it = std::ranges::find(out, who->second.person, &Group::Here::person);
        if (it != out.end()) {
            it->sharing = it->sharing || shares;
            continue;
        }
        out.push_back(
            Group::Here{.person = who->second.person, .name = who->second.name, .sharing = shares});
    }
    std::ranges::sort(out, [](const Group::Here& a, const Group::Here& b) {
        return std::tie(a.name, a.person) < std::tie(b.name, b.person);
    });
    return out;
}

Group People::State::group_of(const GroupId& id, const GroupEntry& entry) const {
    const GroupLink link = entry.link(id);
    return Group{.id = id,
                 .name = told_name(entry.log.name()),
                 .link = to_web_link(link),
                 .room = channel(link),
                 .made = entry.key.has_value(),
                 .since = entry.since,
                 .present = present(id, entry),
                 .here = here_in(id)};
}

void People::State::send_group(const PeerId& peer, const GroupId& group, bool with_log) {
    const GroupEntry& entry = book.groups.at(group);
    Out out(Kind::Group);
    out.bytes(proof(entry.secret, "ratcast group", node.local_id(), peer));
    if (with_log) {
        const std::vector<uint8_t> log = encode(entry.log);
        out.u32(log.size());
        out.bytes(log);
    } else {
        out.u32(0);
    }
    // Who else is a member, for a reset to keep them wherever it is made.
    const size_t count = std::min(entry.members.size(), kMostMembersTold);
    out.u16(count);
    size_t written = 0;
    for (const PersonId& member : entry.members) {
        if (written++ == count) break;
        out.bytes(member.key);
    }
    send(peer, out);
}

void People::State::send_rekey(const PeerId& peer, const GroupId& group) {
    const GroupEntry& entry = book.groups.at(group);
    if (!entry.previous) return;
    Out out(Kind::Rekey);
    out.bytes(proof(*entry.previous, "ratcast rekey", node.local_id(), peer));
    out.bytes(entry.secret);
    const std::vector<uint8_t> log = encode(entry.log);
    out.u32(log.size());
    out.bytes(log);
    send(peer, out);
}

void People::State::forget_proofs(const GroupId& group) {
    for (auto& [peer, groups] : members_met) groups.erase(group);
    here.erase(group);
}

void People::State::tell_members(const GroupId& group) {
    for (const auto& [peer, groups] : members_met)
        if (groups.contains(group)) send_group(peer, group, true);
}

void People::State::send_here(const PeerId& peer, const GroupId& group) {
    const Where where = room_group != group ? Where::Out : sharing ? Where::Sharing : Where::In;
    Out out(Kind::Here);
    out.bytes(group.key);
    out.u8(uint8_t(where));
    send(peer, out);
}

void People::State::tell_here(const GroupId& group) {
    for (const auto& [peer, groups] : members_met)
        if (groups.contains(group)) send_here(peer, group);
}

void People::State::on_group(const PeerId& peer, const PersonId& person,
                             const std::array<uint8_t, 32>& got, std::span<const uint8_t> bytes,
                             const std::vector<PersonId>& members, After& after) {
    if (person == key.id()) return;  // the person's own devices are told the book
    for (auto& [group, entry] : book.groups) {
        if (entry.left) continue;
        // One with the secret before the link's reset: given this one if
        // the reset keeps them, told nothing if not (the old link alone).
        if (entry.previous &&
            same_secret(got, proof(*entry.previous, "ratcast group", peer, node.local_id()))) {
            const std::optional<GroupReset> reset = entry.log.reset();
            if (reset && std::ranges::find(reset->kept, person) != reset->kept.end()) {
                LOG_INFO("people",
                         "group " << group.tag() << "'s new link given to " << person.tag());
                send_rekey(peer, group);
            }
            return;
        }
        if (!same_secret(got, proof(entry.secret, "ratcast group", peer, node.local_id())))
            continue;
        bool known = false;  // anything new kept
        if (!bytes.empty()) {
            const std::optional<GroupLog> theirs = decode_group_log(group, bytes);
            if (theirs && entry.log.merge(group, *theirs)) {
                LOG_INFO("people", "group " << group.tag() << " caught up by " << person.tag());
                known = true;
            }
        }
        // A member, as are those they know of.
        known = entry.members.insert(person).second || known;
        for (const PersonId& member : members) known = entry.members.insert(member).second || known;
        if (known) {
            save();
            update_keys();  // known now: met for it only in its room
            tell_own();
            after.changed = true;
        }
        // What is known here, once to each member met, and whether this
        // device is in its room.
        bool& told = members_met[peer][group];
        if (!told) {
            told = true;
            send_group(peer, group, true);
            send_here(peer, group);
        }
        return;
    }
}

void People::State::on_rekey(const PeerId& peer, const PersonId& person,
                             const std::array<uint8_t, 32>& got, const Secret& secret,
                             std::span<const uint8_t> bytes, After& after) {
    if (person == key.id()) return;
    for (auto& [group, entry] : book.groups) {
        if (entry.left ||
            !same_secret(got, proof(entry.secret, "ratcast rekey", peer, node.local_id())))
            continue;
        const std::optional<GroupLog> theirs = decode_group_log(group, bytes);
        if (!theirs || secret == entry.secret) return;
        GroupLog log = entry.log;
        log.merge(group, *theirs);
        // Only one the maker's last reset marks.
        const std::optional<GroupReset> reset = log.reset();
        if (!reset || reset->mark != secret_mark(GroupLink{group, secret})) return;
        entry.log = std::move(log);
        entry.previous = entry.secret;
        entry.secret = secret;
        // Its members those the reset kept: whoever proved the old secret
        // here since (the old link alone) none.
        entry.members = {reset->kept.begin(), reset->kept.end()};
        entry.at = std::max(seconds_now(), entry.at + 1);
        forget_proofs(group);
        LOG_INFO("people", "group " << group.tag() << "'s link was reset; given the new one by "
                                    << person.tag());
        save();
        update_keys();
        tell_own();
        after.changed = true;
        // A member to them now, by the new secret.
        send_group(peer, group, false);
        return;
    }
}

void People::State::on_here(const PeerId& peer, const PersonId& person, const GroupId& group,
                            Where where, After& after) {
    // Only from one that proved the group's secret.
    const auto proven = members_met.find(peer);
    if (proven == members_met.end() || !proven->second.contains(group)) return;
    const auto sharing_now = [&] {
        for (const Group::Here& who : here_in(group))
            if (who.person == person) return who.sharing;
        return false;
    };
    const bool was_sharing = sharing_now();
    std::map<PeerId, bool>& told = here[group];
    const auto it = told.find(peer);
    if (where == Where::Out) {
        if (it == told.end()) {
            if (told.empty()) here.erase(group);
            return;
        }
        told.erase(it);
        if (told.empty()) here.erase(group);
    } else {
        const bool shares = where == Where::Sharing;
        if (it != told.end() && it->second == shares) return;
        told[peer] = shares;
    }
    after.changed = true;
    if (!was_sharing && sharing_now() && room_group != group) {
        const Group now = group_of(group, book.groups.at(group));
        for (const Group::Here& who : now.here)
            if (who.person == person) after.shares.emplace_back(now, who);
        LOG_INFO("people", person.tag() << " shares in group " << group.tag());
    }
}

void People::State::receive_group(const PeerId& peer, const PersonId& person, In& in,
                                  After& after) {
    const auto got = in.array<32>();
    const size_t size = in.u32();
    if (!in.ok() || size > kMostBook) return;
    const std::span<const uint8_t> log = in.bytes(size);
    // The members it knows, after (none from a version before).
    std::vector<PersonId> members;
    if (in.ok() && !in.done()) {
        const size_t count = in.u16();
        if (count > kMostMembersTold) return;
        for (size_t i = 0; i < count && in.ok(); ++i) members.push_back(PersonId{in.array<32>()});
    }
    if (!in.ok()) return;
    on_group(peer, person, got, log, members, after);
}

void People::State::receive_rekey(const PeerId& peer, const PersonId& person, In& in,
                                  After& after) {
    const auto got = in.array<32>();
    const Secret secret = in.array<16>();
    const size_t size = in.u32();
    if (!in.ok() || size > kMostBook) return;
    const std::span<const uint8_t> log = in.bytes(size);
    if (!in.ok()) return;
    on_rekey(peer, person, got, secret, log, after);
}

void People::State::receive_here(const PeerId& peer, const PersonId& person, In& in, After& after) {
    const GroupId group{in.array<32>()};
    const auto where = Where(in.u8());
    if (!in.ok()) return;
    on_here(peer, person, group, where, after);
}

// ── Groups ──────────────────────────────────────────────────────────────────

Result<Group> People::make_group(std::string name) {
    name = group_name(std::move(name));
    if (name.empty()) return fail(Errc::InvalidArgument);
    State& s = *state_;
    Group made;
    {
        std::lock_guard lock(s.mutex);
        const PersonKey key = PersonKey::generate();
        const GroupId id = GroupId::of(key);
        const uint64_t now = seconds_now();
        GroupEntry& entry = s.book.groups[id];
        entry = GroupEntry{.secret = random_bytes<16>(), .since = now, .at = now};
        entry.key.emplace();
        std::copy(key.seed().begin(), key.seed().end(), entry.key->begin());
        entry.log.append(key, ChangeType::Named, bytes_of(name));
        entry.members.insert(s.key.id());
        s.save();
        s.update_keys();  // its room watched
        s.tell_own();
        made = s.group_of(id, entry);
        LOG_INFO("people", "made group " << id.tag());
    }
    if (s.handlers.changed) s.handlers.changed();
    return made;
}

Result<Group> People::join_group(std::string_view link) {
    const std::optional<GroupLink> parsed = parse_group_link(link);
    if (!parsed) return fail(Errc::InvalidArgument);
    State& s = *state_;
    Group joined;
    {
        std::lock_guard lock(s.mutex);
        GroupEntry& entry = s.book.groups[parsed->group];
        if (entry.at != 0 && !entry.left && entry.secret == parsed->secret)
            return s.group_of(parsed->group, entry);
        const uint64_t now = seconds_now();
        if (entry.at == 0 || entry.left) entry.since = now;
        // Another secret than the one known: kept as the one before, should
        // the log say this is older (a link of before a reset), or not.
        if (entry.at != 0 && entry.secret != parsed->secret) entry.previous = entry.secret;
        entry.secret = parsed->secret;
        entry.left = false;
        entry.settle(parsed->group);
        entry.members.insert(s.key.id());
        entry.at = std::max(now, entry.at + 1);
        s.save();
        s.update_keys();  // its members looked for, its room watched
        s.tell_own();
        joined = s.group_of(parsed->group, entry);
        LOG_INFO("people", "joined group " << parsed->group.tag());
    }
    if (s.handlers.changed) s.handlers.changed();
    return joined;
}

Result<void> People::rename_group(const GroupId& group, std::string name) {
    name = group_name(std::move(name));
    State& s = *state_;
    {
        std::lock_guard lock(s.mutex);
        const auto it = s.book.groups.find(group);
        if (name.empty() || it == s.book.groups.end() || it->second.left || !it->second.key)
            return fail(Errc::InvalidArgument);
        if (it->second.log.name() == name) return {};
        it->second.log.append(PersonKey::from_seed(*it->second.key), ChangeType::Named,
                              bytes_of(name));
        s.save();
        s.tell_own();
        s.tell_members(group);
    }
    if (s.handlers.changed) s.handlers.changed();
    return {};
}

Result<Group> People::reset_group_link(const GroupId& group) {
    State& s = *state_;
    Group reset_now;
    {
        std::lock_guard lock(s.mutex);
        const auto it = s.book.groups.find(group);
        if (it == s.book.groups.end() || it->second.left || !it->second.key)
            return fail(Errc::InvalidArgument);
        GroupEntry& entry = it->second;
        // The members known kept, this person first.
        GroupReset reset;
        reset.kept.push_back(s.key.id());
        for (const PersonId& member : entry.members) {
            if (reset.kept.size() >= GroupReset::kMostKept) break;
            if (member != s.key.id()) reset.kept.push_back(member);
        }
        if (entry.members.size() > reset.kept.size())
            LOG_WARN("people", "group " << group.tag() << " reset keeps " << reset.kept.size()
                                        << " of " << entry.members.size() << " members");
        const Secret secret = random_bytes<16>();
        reset.mark = secret_mark(GroupLink{group, secret});
        entry.log.append(PersonKey::from_seed(*entry.key), ChangeType::Reset, encode(reset));
        // Its members met now, given it at once.
        std::vector<PeerId> told;
        for (const auto& [peer, groups] : s.members_met) {
            const auto who = s.met.find(peer);
            if (groups.contains(group) && who != s.met.end() &&
                std::ranges::find(reset.kept, who->second.person) != reset.kept.end())
                told.push_back(peer);
        }
        entry.previous = entry.secret;
        entry.secret = secret;
        entry.members = {reset.kept.begin(), reset.kept.end()};
        entry.at = std::max(seconds_now(), entry.at + 1);
        s.forget_proofs(group);
        for (const PeerId& peer : told) s.send_rekey(peer, group);
        s.save();
        s.update_keys();
        s.tell_own();
        reset_now = s.group_of(group, entry);
        LOG_INFO("people", "group " << group.tag() << "'s link reset, " << reset.kept.size()
                                    << " member(s) kept");
    }
    if (s.handlers.changed) s.handlers.changed();
    return reset_now;
}

void People::leave_group(const GroupId& group) {
    State& s = *state_;
    {
        std::lock_guard lock(s.mutex);
        const auto it = s.book.groups.find(group);
        if (it == s.book.groups.end() || it->second.left) return;
        it->second.left = true;
        it->second.at = std::max(seconds_now(), it->second.at + 1);
        for (auto& [peer, groups] : s.members_met) groups.erase(group);
        s.here.erase(group);
        s.save();
        s.update_keys();  // neither met for nor watched
        s.tell_own();
        LOG_INFO("people", "left group " << group.tag());
    }
    if (s.handlers.changed) s.handlers.changed();
}

std::vector<Group> People::groups() const {
    std::lock_guard lock(state_->mutex);
    std::vector<Group> out;
    for (const auto& [id, entry] : state_->book.groups)
        if (!entry.left) out.push_back(state_->group_of(id, entry));
    std::ranges::stable_sort(out, [](const Group& a, const Group& b) { return a.name < b.name; });
    return out;
}

std::optional<Group> People::group(const GroupId& group) const {
    std::lock_guard lock(state_->mutex);
    const auto it = state_->book.groups.find(group);
    if (it == state_->book.groups.end() || it->second.left) return std::nullopt;
    return state_->group_of(group, it->second);
}

}  // namespace ratcast
