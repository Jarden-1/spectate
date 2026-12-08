#include "ratcast/client/call.h"
#include "ratcast/client/screen_share.h"

#include <algorithm>
#include <chrono>
#include <type_traits>
#include <utility>

#include "librats/util/logger.h"
#include "ratcast/client/camera_choice.h"
#include "ratcast/session/media_service.h"

namespace ratcast {
namespace {

/// How often what this side needs of the watched's share is looked at, and
/// what its viewers all play at followed.
constexpr Duration kTogetherEvery = std::chrono::milliseconds(100);

/// Whether the first of what `peer` offers plays, with nothing chosen: it is
/// the peer dialed, or none was dialed by peer id.
bool first_of(const CallConfig& config, const PeerId& peer) {
    const PeerId* dialed = config.dial ? std::get_if<PeerId>(&*config.dial) : nullptr;
    return !dialed || peer == *dialed;
}

/// A stream as the log names it: its label, number, codec and size.
std::string described(const StreamDescription& description) {
    std::string text = (description.label.empty() ? "stream" : description.label) + " " +
                       std::to_string(description.id) + " (" + to_string(description.codec);
    if (const VideoFormat* video = description.video()) {
        text += ", " + std::to_string(video->width) + "x" + std::to_string(video->height);
    }
    return text + ")";
}

void log_ended(const PeerId& peer, const StreamDescription& description) {
    LOG_INFO("call", "stopped playing " << described(description) << " of " << peer.short_hex());
}

}  // namespace

// ── What plays ──────────────────────────────────────────────────────────────

template <typename Player>
bool Call::plays(const Playing<Player>& slot, const PeerId& peer, StreamId stream) {
    return slot && slot.player->peer() == peer && slot.description.id == stream;
}

template <typename Player>
void Call::play(Playing<Player>& slot, const PeerId& peer, const StreamDescription& description,
                std::vector<std::function<void()>>& events) {
    const CallPlayback& playback = config_.playback;
    MediaSession& media = session();
    std::unique_ptr<AudioMixer::Input> output;
    std::unique_ptr<Player> player;
    if constexpr (std::is_same_v<Player, VideoPlayer>) {
        // A camera keeps its own time; the other pictures go with the sound.
        const bool camera = description.label == kCameraLabel;
        VideoPlayer::Sink sink = camera ? playback.cameras(peer) : playback.pictures;
        if (!sink) return;
        VideoPlayerConfig video = playback.video;
        video.sync = camera ? nullptr : &sync_;
        if (!camera && playback.picture_queue_frames)
            video.max_queued_frames = *playback.picture_queue_frames;
        player = std::make_unique<VideoPlayer>(media, peer, description, std::move(sink), video);
    } else if constexpr (std::is_same_v<Player, AudioPlayer>) {
        // A voice keeps its own time; the other sound goes with the pictures.
        const bool voice = description.label == kVoiceLabel;
        AudioPlayer::Observer observer;
        if (playback.heard) {
            observer = [&heard = playback.heard, peer](Timestamp capture_time,
                                                       Timestamp play_time) {
                heard(peer, capture_time, play_time);
            };
        }
        output = mixer_->input(!voice);
        if (!voice) {
            output->set_volume(share_volume_);
        } else if (const auto set = volumes_.find(peer); set != volumes_.end()) {
            output->set_volume(set->second);
        } else {
            output->set_volume(voice_volume_);
        }
        const AudioPlayerConfig audio{.sync = voice ? nullptr : &sync_,
                                      .min_delay = voice ? playback.voice_min_delay : Duration{}};
        player = std::make_unique<AudioPlayer>(media, peer, description, *output, audio,
                                               std::move(observer));
    } else {
        player = std::make_unique<DataPlayer>(media, peer, description, *playback.feed,
                                              playback.feed_config);
    }
    Result<void> started = player->start();
    if (started) {
        LOG_INFO("call", "playing " << described(description) << " of " << peer.short_hex());
        slot = {std::move(output), std::move(player), description};
    } else {
        LOG_WARN("call", "cannot play " << described(description) << " of " << peer.short_hex()
                                        << ": " << to_string(started.error()));
    }
    events.push_back([this, peer, description, started] {
        notify(handlers_.playing, peer, description, started);
    });
}

void Call::announced(const PeerId& peer, const StreamDescription& description) {
    std::vector<std::function<void()>> events;
    {
        std::lock_guard lock(playing_);
        if (closing_) return;
        // A change to pictures that play: the player follows it.
        const auto member = members_.find(peer);
        for (Playing<VideoPlayer>* slot :
             {&video_, member != members_.end() ? &member->second.camera : nullptr}) {
            if (!slot || !plays(*slot, peer, description.id)) continue;
            slot->player->update(description);
            slot->description = description;
            return;
        }
        offer(peer, description, events);
    }
    for (const auto& event : events) event();
}

void Call::offer(const PeerId& peer, const StreamDescription& description,
                 std::vector<std::function<void()>>& events) {
    const CallPlayback& playback = config_.playback;
    switch (description.kind()) {
        case MediaKind::Video:
            if (description.label == kCameraLabel) {
                if (!playback.cameras) return;
                // Past the most, follow_speakers() decides.
                const size_t most = playback.most_cameras;
                if (most != 0 && std::ranges::count_if(members_, [](const auto& member) {
                                     return bool(member.second.camera);
                                 }) >= ptrdiff_t(most)) {
                    return;
                }
                Member& member = members_[peer];
                if (!member.camera) play(member.camera, peer, description, events);
                if (member.empty()) members_.erase(peer);
            } else if (playback.pictures && !video_ && watches(peer)) {
                play(video_, peer, description, events);
            }
            return;
        case MediaKind::Audio:
            if (!playback.sound) return;
            if (description.label == kVoiceLabel) {
                Member& member = members_[peer];
                if (!member.voice) play(member.voice, peer, description, events);
                if (member.empty()) members_.erase(peer);
            } else if (!sound_ && watches(peer)) {
                play(sound_, peer, description, events);
            }
            return;
        case MediaKind::Data:
            if (playback.feed && !feed_ && first_of(config_, peer)) {
                play(feed_, peer, description, events);
            }
            return;
    }
}

bool Call::watches(const PeerId& peer) const {
    if (chosen_) return watched_ == peer;
    // The first offered: the pictures and the sound of one peer.
    if (video_) return video_.player->peer() == peer;
    if (sound_) return sound_.player->peer() == peer;
    return first_of(config_, peer);
}

void Call::watch(std::optional<PeerId> peer) {
    // Stopped outside the lock, as in the destructor.
    Playing<VideoPlayer> video;
    Playing<AudioPlayer> sound;
    std::vector<std::pair<PeerId, StreamDescription>> ended;
    {
        std::lock_guard lock(playing_);
        if (closing_) return;
        chosen_ = true;
        watched_ = std::move(peer);
        LOG_INFO("call", "watching " << (watched_ ? watched_->short_hex() : std::string("nobody")));
        if (video_ && !watches(video_.player->peer())) {
            ended.emplace_back(video_.player->peer(), video_.description);
            video = std::move(video_);
        }
        if (sound_ && !watches(sound_.player->peer())) {
            ended.emplace_back(sound_.player->peer(), sound_.description);
            sound = std::move(sound_);
        }
    }
    video.reset();
    sound.reset();
    for (const auto& [from, description] : ended) {
        log_ended(from, description);
        notify(handlers_.ended, from, description);
        leave_together(from);
    }
    if (!ended.empty()) sync_.forget();
    play_watched();
}

void Call::play_watched() {
    std::vector<std::function<void()>> events;
    {
        std::lock_guard lock(playing_);
        if (closing_) return;
        for (const OfferedStream& offered : session().offered()) {
            const StreamDescription& description = offered.description;
            // Voices, cameras and a feed play whoever is watched.
            if (description.kind() == MediaKind::Data || description.label == kVoiceLabel ||
                description.label == kCameraLabel) {
                continue;
            }
            offer(offered.peer, description, events);
        }
    }
    for (const auto& event : events) event();
}

void Call::follow_speakers() {
    // Stopped outside the lock, as in the destructor.
    std::vector<Playing<VideoPlayer>> stopped;
    std::vector<std::pair<PeerId, StreamDescription>> ended;
    std::vector<std::function<void()>> events;
    {
        std::lock_guard lock(playing_);
        if (closing_) return;
        std::vector<OfferedStream> cameras = session().offered();
        std::erase_if(cameras, [](const OfferedStream& offered) {
            return offered.description.kind() != MediaKind::Video ||
                   offered.description.label != kCameraLabel;
        });
        std::sort(cameras.begin(), cameras.end(),
                  [](const OfferedStream& a, const OfferedStream& b) { return a.peer < b.peer; });
        std::vector<CameraOffer> offers;
        offers.reserve(cameras.size());
        for (const OfferedStream& offered : cameras) {
            CameraOffer& offer = offers.emplace_back(CameraOffer{.peer = offered.peer});
            const auto member = members_.find(offered.peer);
            if (member == members_.end()) continue;
            offer.shown = bool(member->second.camera);
            if (member->second.voice) offer.spoke = member->second.voice.player->stats().heard;
        }
        const std::vector<PeerId> chosen = choose_cameras(offers, config_.playback.most_cameras);
        const auto is_chosen = [&](const PeerId& peer) {
            return std::ranges::find(chosen, peer) != chosen.end();
        };
        for (auto it = members_.begin(); it != members_.end();) {
            Playing<VideoPlayer>& camera = it->second.camera;
            if (camera && !is_chosen(it->first)) {
                ended.emplace_back(it->first, camera.description);
                stopped.push_back(std::move(camera));
            }
            it = it->second.empty() ? members_.erase(it) : std::next(it);
        }
        for (const OfferedStream& offered : cameras) {
            if (!is_chosen(offered.peer)) continue;
            Member& member = members_[offered.peer];
            if (!member.camera) play(member.camera, offered.peer, offered.description, events);
            if (member.empty()) members_.erase(offered.peer);
        }
    }
    for (Playing<VideoPlayer>& camera : stopped) camera.reset();
    for (const auto& [peer, description] : ended) {
        log_ended(peer, description);
        notify(handlers_.ended, peer, description);
    }
    for (const auto& event : events) event();
}

void Call::withdrawn(const PeerId& peer, StreamId stream) {
    // Stopped outside the lock, as in the destructor.
    Playing<VideoPlayer> video;
    Playing<AudioPlayer> sound;
    std::unique_ptr<DataPlayer> replaced;  ///< the feed that ended before, done or not
    std::optional<StreamDescription> ended;
    bool watched = false;  ///< what ended was the watched pictures or sound
    {
        std::lock_guard lock(playing_);
        if (plays(video_, peer, stream)) {
            ended = video_.description;
            video = std::move(video_);
            watched = true;
        } else if (plays(sound_, peer, stream)) {
            ended = sound_.description;
            sound = std::move(sound_);
            watched = true;
        } else if (plays(feed_, peer, stream)) {
            ended = feed_.description;
            // What it holds is still to be written out, each at its time.
            feed_.player->finish();
            replaced = std::exchange(ended_feed_, std::move(feed_.player));
        } else if (const auto it = members_.find(peer); it != members_.end()) {
            Member& member = it->second;
            if (plays(member.camera, peer, stream)) {
                ended = member.camera.description;
                video = std::move(member.camera);
            } else if (plays(member.voice, peer, stream)) {
                ended = member.voice.description;
                sound = std::move(member.voice);
            }
            if (member.empty()) members_.erase(it);
        }
    }
    video.reset();
    sound.reset();
    replaced.reset();
    if (ended) {
        log_ended(peer, *ended);
        notify(handlers_.ended, peer, *ended);
    }
    if (watched) {
        leave_together(peer);
        sync_.forget();  // for whoever's next
        play_watched();
    }
}

void Call::received(const PeerId& peer, EncodedFrame frame) {
    std::lock_guard lock(playing_);
    const StreamId stream = frame.info.stream;
    if (plays(video_, peer, stream)) {
        // Recorded where this side shares nothing, as they will be shown:
        // when the sound captured with them is heard.
        if (const std::shared_ptr<Recorder> recording = recorder();
            recording && screens_ == 0 && recording->takes_stream_video()) {
            const std::optional<Duration> shown = sync_.shown_after();
            recording->picture(
                peer, video_.description, frame.info, frame.payload,
                shown ? frame.info.capture_time + *shown : SteadyClock::instance().now());
        }
        video_.player->push(std::move(frame));
        keep_together(peer);
    } else if (plays(sound_, peer, stream)) {
        if (const auto recording = recorder(); recording && recording->game_audio_only() &&
                                               screens_ == 0 && stream == kScreenSoundStream) {
            const auto shown = sync_.shown_after();
            FrameInfo info = frame.info;
            info.capture_time = shown ? info.capture_time + *shown : SteadyClock::instance().now();
            recording->sound(sound_.description, info, frame.payload);
        }
        sound_.player->push(std::move(frame));
        keep_together(peer);
    } else if (plays(feed_, peer, stream)) {
        feed_.player->push(std::move(frame));
    } else if (const auto it = members_.find(peer); it != members_.end()) {
        Member& member = it->second;
        if (plays(member.voice, peer, stream)) {
            member.voice.player->push(std::move(frame));
        } else if (plays(member.camera, peer, stream)) {
            member.camera.player->push(std::move(frame));
        }
    }
}

void Call::keep_together(const PeerId& peer) {
    if (!config_.playback.together) return;
    const Timestamp now = SteadyClock::instance().now();
    if (now - together_at_ < kTogetherEvery) return;
    together_at_ = now;
    MediaSession& media = session();
    if (const std::optional<Duration> need = sync_.need()) media.set_playout_need(peer, *need);
    sync_.play_together(media.common_playout(peer));
}

void Call::leave_together(const PeerId& peer) {
    if (config_.playback.together) session().set_playout_need(peer, std::nullopt);
}

std::optional<ReceivedVideoStats> Call::video_stats() const {
    std::lock_guard lock(playing_);
    return stats_of(video_);
}

std::map<PeerId, ReceivedVideoStats> Call::camera_stats() const {
    std::map<PeerId, ReceivedVideoStats> cameras;
    std::lock_guard lock(playing_);
    for (const auto& [peer, member] : members_) {
        if (std::optional<ReceivedVideoStats> camera = stats_of(member.camera)) {
            cameras.emplace(peer, std::move(*camera));
        }
    }
    return cameras;
}

std::optional<ReceivedVideoStats> Call::stats_of(const Playing<VideoPlayer>& slot) const {
    if (!slot) return std::nullopt;
    const std::optional<IncomingStreamStats> stream =
        media_->session().incoming_stats(slot.player->peer(), slot.player->stream());
    if (!stream) return std::nullopt;
    return ReceivedVideoStats{slot.player->peer(), slot.player->stats(), *stream};
}

std::optional<AudioPlayerStats> Call::sound_stats() const {
    std::lock_guard lock(playing_);
    if (!sound_) return std::nullopt;
    return sound_.player->stats();
}

void Call::set_volume(const PeerId& peer, float volume) {
    volume = volume > 0.0f ? volume : 0.0f;  // as the mixer takes it, NaN 0
    std::lock_guard lock(playing_);
    if (volume == voice_volume_) {
        volumes_.erase(peer);
    } else {
        volumes_[peer] = volume;
    }
    const auto member = members_.find(peer);
    if (member != members_.end() && member->second.voice) {
        member->second.voice.output->set_volume(volume);
    }
}

float Call::volume(const PeerId& peer) const {
    std::lock_guard lock(playing_);
    const auto set = volumes_.find(peer);
    return set != volumes_.end() ? set->second : voice_volume_;
}

void Call::set_share_volume(float volume) {
    volume = volume > 0.0f ? volume : 0.0f;  // as the mixer takes it, NaN 0
    std::lock_guard lock(playing_);
    share_volume_ = volume;
    if (sound_) sound_.output->set_volume(volume);
}

void Call::set_voice_volume(float volume) {
    volume = volume > 0.0f ? volume : 0.0f;
    std::lock_guard lock(playing_);
    voice_volume_ = volume;
    for (auto& [peer, member] : members_) {
        if (member.voice && !volumes_.contains(peer)) member.voice.output->set_volume(volume);
    }
}

float Call::share_volume() const {
    std::lock_guard lock(playing_);
    return share_volume_;
}

std::vector<PeerId> Call::speaking(Duration hold) const {
    const Timestamp now = SteadyClock::instance().now();
    std::vector<PeerId> speaking;
    std::lock_guard lock(playing_);
    for (const auto& [peer, member] : members_) {
        if (!member.voice) continue;
        const std::optional<Timestamp> heard = member.voice.player->stats().heard;
        if (heard && now - *heard < hold) speaking.push_back(peer);
    }
    return speaking;
}

std::vector<PeerId> Call::cameras() const {
    std::vector<PeerId> peers;
    std::lock_guard lock(playing_);
    for (const auto& [peer, member] : members_) {
        if (member.camera) peers.push_back(peer);
    }
    return peers;
}

std::map<PeerId, AudioPlayerStats> Call::voice_stats() const {
    std::map<PeerId, AudioPlayerStats> voices;
    std::lock_guard lock(playing_);
    for (const auto& [peer, member] : members_) {
        if (member.voice) voices.emplace(peer, member.voice.player->stats());
    }
    return voices;
}

std::optional<DataPlayerStats> Call::feed_stats() const {
    std::lock_guard lock(playing_);
    const DataPlayer* feed = feed_ ? feed_.player.get() : ended_feed_.get();
    if (!feed) return std::nullopt;
    return feed->stats();
}

PlayoutClockStats Call::sync_stats() const { return sync_.stats(); }

}  // namespace ratcast
