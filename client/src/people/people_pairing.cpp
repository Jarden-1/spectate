#include "people_state.h"

#include <utility>

#include "bytes.h"

#include "librats/util/logger.h"

namespace ratcast {
using namespace people_wire;

Out People::State::grant() const {
    Out out(Kind::Grant);
    out.bytes(key.seed());
    out.text32(to_json(book));
    return out;
}

void People::State::append_pairing_keys(std::vector<std::string>& keys) const {
    if (pairing && Steady::now() < pairing->until)
        keys.push_back(meeting_key(key.id(), pairing->secret));
    if (joining) keys.push_back(meeting_key(joining->person, joining->secret));
}

void People::State::expire_device_link() {
    if (pairing && Steady::now() >= pairing->until && !pairing->asking) pairing.reset();
}

void People::State::finish_device_pairing(const PeerId& peer) {
    // The device given the person has it: the link's work is done.
    if (pairing && pairing->granted == peer) {
        pairing.reset();
        update_keys();
    }
}

void People::State::device_pairing_disconnected(const PeerId& peer) {
    if (pairing && pairing->asking == peer) pairing->asking.reset();
}

void People::State::send_pair_request(const PeerId& peer, const PersonId& person) {
    if (joining && joining->person == person) {
        Out out(Kind::Pair);
        out.bytes(proof(joining->secret, "ratcast pair", node.local_id(), peer));
        out.text8(config.device_name);
        send(peer, out);
    }
}

void People::State::receive_pair_request(const PeerId& peer, const std::string& known_name, In& in,
                                         After& after) {
    const auto got = in.array<32>();
    const std::string name = told_name(in.text(in.u8()));
    if (!in.ok()) return;
    if (!pairing || Steady::now() >= pairing->until || pairing->asking) return;
    if (!same_secret(got, proof(pairing->secret, "ratcast pair", peer, node.local_id()))) return;
    if (pairing->granted) {
        if (pairing->granted == peer) send(peer, grant());
        return;
    }
    pairing->asking = peer;
    LOG_INFO("people", "device " << peer.short_hex() << " asks to be this person");
    after.device_asks = name.empty() ? known_name : name;
}

void People::State::receive_pair_grant(const PersonId& person, In& in, After& after) {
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
}

void People::State::receive_pair_refusal(const PersonId& person, After& after) {
    if (joining && person == joining->person) {
        joining.reset();
        after.joined = false;
    }
}

std::string People::device_link() {
    State& s = *state_;
    std::lock_guard lock(s.mutex);
    s.pairing = State::Pairing{.secret = random_bytes<16>(),
                               .until = State::Steady::now() + s.config.device_link_for};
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
    for (const PeerId& peer : s.met_of(parsed->person)) s.send_pair_request(peer, parsed->person);
    return {};
}

}  // namespace ratcast
