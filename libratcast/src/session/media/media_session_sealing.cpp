#include "media_session_sealing.h"

#include "wire/frame_codec.h"

namespace ratcast {
namespace {

using namespace std::chrono_literals;

/// A new key is sealed under this long after it was told: told reliably, it has
/// a few round trips to arrive before the first frame sealed under it.
constexpr Duration kRekeyAfter = 1s;

}  // namespace

// ── Sealing ─────────────────────────────────────────────────────────────────

void MediaSession::give_key(const PeerId& peer, bool again) {
    if (!config_.seal) return;
    if (!again && !entitled(peer)) return;
    std::vector<Buffer> messages;
    {
        std::lock_guard lock(sealing_->mutex);
        const bool keyed =
            again ? sealing_->keyed.contains(peer) : sealing_->keyed.insert(peer).second;
        if (!keyed) return;
        messages = sealing_->messages();
    }
    for (const Buffer& message : messages) network_.send_reliable(peer, message);
}

void MediaSession::rekey_without(const PeerId& peer, Timestamp now) {
    std::vector<PeerId> keyed;
    Buffer message;
    {
        std::lock_guard lock(sealing_->mutex);
        sealing_->given.erase(peer);
        if (sealing_->keyed.erase(peer) == 0) return;
        // A next key it was told goes too: another in its place.
        sealing_->next = sealing_->make(now + kRekeyAfter);
        message =
            wire::encode_control(wire::FrameKey{sealing_->next->key.kid(), sealing_->next->base});
        keyed.assign(sealing_->keyed.begin(), sealing_->keyed.end());
    }
    for (const PeerId& other : keyed) network_.send_reliable(other, message);
}

std::optional<Buffer> MediaSession::open(const PeerId& origin, const PeerId& from,
                                         const wire::FrameHeader& header,
                                         std::span<const uint8_t> message) {
    if (!header.sealed) {
        // Its sender's own word, over a connection only it holds; passed on by
        // another, anyone's.
        if (config_.seal && from != origin) return std::nullopt;
        return Buffer::copy_of(message).slice(header.size);
    }
    const std::span<const uint8_t> sealed = message.subspan(header.size);
    const Result<sframe::ReadHeader> read = sframe::read_header(sealed);
    if (!read) return std::nullopt;
    const std::optional<sframe::Key> key = sealing_->of(origin, read->header.kid);
    if (!key) return std::nullopt;
    Result<Buffer> plain = key->open(*read, message.first(header.size), sealed);
    if (!plain) return std::nullopt;
    return std::move(*plain);
}

}  // namespace ratcast
