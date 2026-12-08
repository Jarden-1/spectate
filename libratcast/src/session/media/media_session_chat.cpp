#include "ratcast/session/media_session.h"

#include <algorithm>
#include <mutex>
#include <utility>

#include "wire/control_codec.h"

namespace ratcast {

// ── What is said ────────────────────────────────────────────────────────────

Result<ChatMessage> MediaSession::say(std::string text, WallTime now,
                                      std::vector<ChatAttachment> attachments) {
    if (config_.forwarder) return fail(Errc::Unsupported);
    ChatMessage message{.author = network_.local_id(),
                        .text = std::move(text),
                        .attachments = std::move(attachments)};
    if (message.author.is_zero()) return fail(Errc::Unavailable);
    {
        std::lock_guard lock(presence_mutex_);
        if (presence_) message.name = presence_->name;
    }
    // Stamped, kept and sent under the lock: two said at once go in the order
    // they were said.
    std::lock_guard lock(chat_mutex_);
    message.sent = std::max(now, last_said_ + WallTime::duration{1});
    if (!is_valid(message)) return fail(Errc::InvalidArgument);
    last_said_ = message.sent;
    chat_.add(message);
    const Buffer said =
        wire::encode_control(wire::Chat{message.sent, message.text, message.attachments});
    for (const PeerId& peer : connected_peers()) {
        if (entitled(peer)) network_.send_reliable(peer, said);
    }
    return message;
}

std::vector<ChatMessage> MediaSession::chat() const {
    std::lock_guard lock(chat_mutex_);
    return {chat_.messages().begin(), chat_.messages().end()};
}

void MediaSession::on_chat(const PeerId& peer, ChatMessage message, bool told) {
    if (config_.forwarder || !find_peer(peer) || !entitled(peer)) return;
    if (!told) {
        message.author = peer;
        if (std::optional<Presence> said = presence(peer)) message.name = std::move(said->name);
    }
    {
        std::lock_guard lock(chat_mutex_);
        if (!chat_.add(message)) return;
    }
    if (handlers_.said) handlers_.said(message);
}

void MediaSession::tell_chat(const PeerId& peer) {
    if (config_.forwarder || !entitled(peer)) return;
    std::vector<Buffer> told;
    {
        std::lock_guard lock(chat_mutex_);
        told.reserve(chat_.messages().size());
        for (const ChatMessage& message : chat_.messages()) {
            told.push_back(wire::encode_control(wire::ChatTold{message}));
        }
    }
    for (const Buffer& message : told) network_.send_reliable(peer, message);
}

Result<void> MediaSession::ask_file(const PeerId& peer, const FileId& id) {
    if (config_.forwarder) return fail(Errc::Unsupported);
    if (!find_peer(peer)) return fail(Errc::Unavailable);
    if (!entitled(peer)) return fail(Errc::InvalidArgument);
    network_.send_reliable(peer, wire::encode_control(wire::FileAsk{id}));
    return {};
}

void MediaSession::no_file(const PeerId& peer, const FileId& id) {
    if (config_.forwarder || !find_peer(peer)) return;
    network_.send_reliable(peer, wire::encode_control(wire::FileNone{id}));
}

void MediaSession::on_file_message(const PeerId& peer, const FileId& id, bool asked) {
    if (config_.forwarder || !find_peer(peer) || !entitled(peer)) return;
    const auto& handler = asked ? handlers_.file_asked : handlers_.no_file;
    if (handler) handler(peer, id);
}

}  // namespace ratcast
