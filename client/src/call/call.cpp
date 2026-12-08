#include "ratcast/client/call.h"
#include "ratcast/client/screen_share.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <sstream>
#include <string>
#include <type_traits>
#include <utility>

#include "file_exchange.h"
#include "ratcast/session/media_service.h"

#include "librats/subsystems/dht_discovery.h"
#include "librats/subsystems/file_transfer.h"
#include "librats/subsystems/hole_punch.h"
#include "librats/subsystems/peer_exchange.h"
#include "librats/subsystems/port_mapping_service.h"
#include "librats/subsystems/reconnection.h"
#include "librats/subsystems/relay.h"
#include "librats/subsystems/rendezvous.h"
#include "librats/util/logger.h"
#include "librats/util/network_utils.h"
#include "room_direct.h"

namespace ratcast {
namespace {

/// The DHT key a discoverable call is found under: its own peer id, where it
/// and whoever looks for it meet.
std::string discovery_key(const PeerId& peer) { return "ratcast/stream/" + peer.to_hex(); }

const PeerId* dialed_peer(const CallConfig& config) {
    return config.dial ? std::get_if<PeerId>(&*config.dial) : nullptr;
}

/// The room called by its secret, if one is.
const RoomSecret* dialed_room(const CallConfig& config) {
    return config.dial ? std::get_if<RoomSecret>(&*config.dial) : nullptr;
}

/// A call dialing by peer id listens, for the other side to dial back, and
/// a room's member, for those who join later.
bool listens(const CallConfig& config) {
    return config.listen || dialed_peer(config) || dialed_room(config) || config.mesh;
}

librats::NodeConfig node_config(const CallConfig& config) {
    librats::NodeConfig node;
    node.listen_port = config.port;
    node.enable_listen = listens(config);
    node.bind_address = config.bind_address;
    node.data_dir = config.data_dir;
    node.protocol = config.protocol;
    node.enable_network_monitor = config.watch_network;
    node.enable_tcp = config.tcp;
    node.enable_udp = config.udp;
    node.udp_idle_timeout =
        std::chrono::duration_cast<std::chrono::milliseconds>(config.lost_after);
    // Paths are sampled every 100 ms, as MediaService's rate control asks.
    return node;
}

/// An address the other side may reach: not loopback, not link-local (which
/// would need an interface to go with it).
bool invitable(std::string_view address) {
    return !address.starts_with("127.") && address != "::1" && !address.starts_with("169.254.") &&
           !address.starts_with("fe80:") && !address.starts_with("FE80:") &&
           address.find('%') == std::string_view::npos;
}

bool is_ipv6(std::string_view address) { return address.find(':') != std::string_view::npos; }

}  // namespace

// ── Published streams ───────────────────────────────────────────────────────

struct Call::Published {
    explicit Published(std::string label) : label(std::move(label)) {}
    virtual ~Published() = default;
    virtual void stop() = 0;
    virtual PublisherStats stats() const = 0;
    virtual void request_keyframe() {}
    virtual void set_bitrate(uint32_t) {}
    virtual Result<void> switch_source(std::unique_ptr<VideoSource>&) {
        return fail(Errc::InvalidArgument);
    }
    virtual Result<void> set_size(uint32_t, bool) { return fail(Errc::InvalidArgument); }

    virtual Result<void> set_cadence(VideoCadence, VideoPublisher::EndHandler) {
        return fail(Errc::InvalidArgument);
    }

    const std::string label;
    /// Pictures other than a camera's: what a recording takes before those
    /// watched.
    bool screen = false;
};

/// A source and its publisher: stopped (or destroyed) before the source.
template <typename Source, typename Publisher>
struct Call::PublishedAs final : Published {
    static constexpr bool kVideo = std::is_same_v<Publisher, VideoPublisher>;

    template <typename Config>
    PublishedAs(std::unique_ptr<Source> source, MediaSession& session, Config config)
        : Published(config.label),
          source(std::move(source)),
          publisher(session, std::move(config)) {
        screen = kVideo && label != kCameraLabel;
    }

    void stop() override { publisher.stop(); }
    PublisherStats stats() const override { return publisher.stats(); }
    void request_keyframe() override {
        if constexpr (kVideo) publisher.request_keyframe();
    }
    void set_bitrate(uint32_t bits_per_second) override {
        if constexpr (kVideo) publisher.set_bitrate(bits_per_second);
    }
    /// `next` published in place of the source, which it then holds, to go
    /// with it.
    Result<void> switch_source(std::unique_ptr<VideoSource>& next) override {
        if constexpr (kVideo) {
            std::lock_guard lock(switching);
            if (Result<void> switched = publisher.switch_source(*next); !switched) return switched;
            source.swap(next);
            return {};
        } else {
            return Published::switch_source(next);
        }
    }
    Result<void> set_size(uint32_t max_lines, bool adapt) override {
        if constexpr (kVideo) {
            publisher.set_size(max_lines, adapt);
            return {};
        } else {
            return Published::set_size(max_lines, adapt);
        }
    }

    Result<void> set_cadence(VideoCadence cadence, VideoPublisher::EndHandler completed) override {
        if constexpr (kVideo)
            return publisher.set_cadence(cadence, std::move(completed));
        else
            return Published::set_cadence(cadence, std::move(completed));
    }

    std::mutex switching;  ///< over `source`, for switch_source()
    std::unique_ptr<Source> source;
    Publisher publisher;
};

// ── The call ────────────────────────────────────────────────────────────────

Result<std::unique_ptr<Call>> Call::start(CallConfig config, CallHandlers handlers) {
    std::unique_ptr<Call> call(new Call(std::move(config), std::move(handlers)));
    if (!call->node_.start()) {
        LOG_WARN("call", "the node did not start");
        return fail(Errc::Unavailable);
    }
    const CallConfig& made = call->config_;
    std::ostringstream servers;
    for (const librats::HostEndpoint& server : made.servers) servers << " " << server.to_string();
    LOG_INFO("call", (made.mesh ? "room" : "call")
                         << " started as " << call->id().short_hex() << ", port " << call->port()
                         << (made.dht ? "" : ", no DHT")
                         << (made.servers.empty() ? "" : ", servers") << servers.str());
    if (const PeerId* dialed = dialed_peer(made)) {
        LOG_INFO("call", "looking for " << dialed->short_hex());
    } else if (dialed_room(made)) {
        LOG_INFO("call", "meeting the room's members");
    } else if (made.dial) {
        LOG_INFO("call", "dialing " << std::get<librats::HostEndpoint>(*made.dial).to_string());
    }
    if (call->config_.dial) {
        if (const auto* endpoint = std::get_if<librats::HostEndpoint>(&*call->config_.dial)) {
            call->node_.connect(endpoint->host, endpoint->port);
        }
    }
    const CallPlayback& playback = call->config_.playback;
    if (playback.cameras && playback.most_cameras != 0) {
        call->speakers_ = std::jthread([raw = call.get()](std::stop_token stop) {
            std::unique_lock lock(raw->speakers_mutex_);
            while (!raw->speakers_wake_.wait_for(lock, stop, std::chrono::milliseconds(200),
                                                 [&] { return stop.stop_requested(); })) {
                lock.unlock();
                raw->follow_speakers();
                lock.lock();
            }
        });
    }
    return call;
}

Call::Call(CallConfig config, CallHandlers handlers)
    : config_(std::move(config)),
      handlers_(std::move(handlers)),
      node_(node_config(config_)),
      known_servers_(!config_.known_servers_file.empty() || config_.data_dir.empty()
                         ? config_.known_servers_file
                         : (std::filesystem::path(config_.data_dir) / KnownServers::kFile).string(),
                     config_.built_in_servers),
      sync_(SteadyClock::instance(), config_.playback.sync) {
    if (config_.playback.sound) mixer_.emplace(*config_.playback.sound);
    // What it sends is sealed end to end, its key given to members alone: a
    // server that carries or forwards it reads nothing.
    media_ = node_.add_subsystem(std::make_unique<MediaService>(
        session_handlers(),
        SessionConfig{
            .capture_clock = config_.capture_clock,
            .relays = config_.relays,
            .entitled = [this](const PeerId& peer) { return !is_server(peer); },
            .window_forwarder = config_.screen_via_server || config_.screen_direct_first
                                    ? std::function<bool(const PeerId&)>(
                                          [this](const PeerId& peer) { return is_server(peer); })
                                    : std::function<bool(const PeerId&)>{},
            .prefer_direct_window = config_.screen_direct_first},
        std::chrono::milliseconds(10),
        config_.managed_room ? Admission::Required : Admission::Everyone));
    // What this side decodes, for senders to code their pictures to it in.
    if (config_.playback.pictures || config_.playback.cameras)
        decodes_ = config_.playback.decodes.value_or(live_video_decoders());
    // The files of what is said: each sent on a lane of its own, below every
    // other — a file never holds up what is played.
    if (!config_.files_dir.empty()) {
        const std::string folder = config_.files_dir;
        librats::FileTransfer::Config files;
        files.temp_directory = folder + "/.partial";
        files.offer_timeout_secs = 30;
        auto* transfer = node_.add_subsystem(std::make_unique<librats::FileTransfer>(files));
        files_ = std::make_unique<FileExchange>(
            *transfer, session(), folder, [this] { return peers(); },
            FileExchange::Handlers{
                .progress =
                    [this](const FileId& id, uint64_t received, uint64_t size) {
                        notify(handlers_.file_progress, id, received, size);
                    },
                .fetched =
                    [this](const FileId& id, Result<std::string> path) {
                        notify(handlers_.file_fetched, id, path);
                    },
            });
    }
    if (config_.identity) identity_ = encode(config_.identity(node_.local_id()));
    if (!decodes_.empty() || !identity_.empty()) {
        Presence presence;
        presence.decodes = decodes_;
        presence.identity = identity_;
        (void)session().set_presence(presence);
    }
    // One key to meet under: the room's, the peer dialed, or this call's
    // own — in the DHT, where whoever is met dials the port the router forwards, if it
    // does (a NAT then needs no punch), and at servers, which tell each side
    // where the other's NAT maps it and carry what no punch gets through.
    // A room's member joined by address meets nobody so, but knows a server
    // its peers name for one.
    const PeerId* dialed = dialed_peer(config_);
    const RoomSecret* room = dialed_room(config_);
    const bool meets = dialed || room || config_.discoverable;
    librats::Rendezvous::Config meeting;
    if (meets) {
        const std::string key =
            room ? room_key(*room) : discovery_key(dialed ? *dialed : node_.local_id());
        if (config_.room_direct_endpoints && config_.managed_room) {
            auto* mapping = node_.add_subsystem(std::make_unique<librats::PortMappingService>(
                librats::PortMappingConfig{.lease_duration_seconds = 120}));
            room_direct_ = std::make_unique<RoomDirect>(node_, *mapping);
        } else if (config_.dht) {
            node_.add_subsystem(std::make_unique<librats::PortMappingService>());
        }
        if (config_.dht) {
            librats::DhtDiscovery::Config discovery;
            discovery.discovery_key = key;
            discovery.data_dir = config_.data_dir;
            discovery.seed_dir = config_.dht_seed_dir;
            discovery.search_interval = std::chrono::seconds(10);
            node_.add_subsystem(std::make_unique<librats::DhtDiscovery>(std::move(discovery)));
        }
        meeting.keys = {key};
        // And the servers of the key: the same at every member that knows
        // much the same ones.
        if (config_.chosen_servers > 0) {
            meeting.candidates = known_servers_.all();
            meeting.choose = config_.chosen_servers;
        }
    }
    if (meets || config_.mesh) {
        // A room's members met by address are carried by a server they all
        // reach too, where no punch gets through.
        meeting.servers = config_.servers;
        rendezvous_ = node_.add_subsystem(std::make_unique<librats::Rendezvous>(meeting));
        // A server learnt of from a member was taken for a member as it came.
        rendezvous_->on_server_found([this](const PeerId& peer) {
            if (config_.managed_room) {
                media_->admit(peer);
                session().recognize_forwarder(peer);
            }
            notify(handlers_.left, peer);
        });
        rendezvous_->on_servers(
            [this](const PeerId& server, const std::vector<librats::Address>& told) {
                LOG_DEBUG("call", "server " << server.short_hex() << " told of " << told.size()
                                            << " other server(s)");
                std::vector<librats::HostEndpoint> servers;
                for (const librats::Address& at : told)
                    servers.emplace_back(at.ip.to_string(), at.port);
                known_servers_.told(servers);
            });
        node_.add_subsystem(std::make_unique<librats::HolePunch>());
        // And by each other: two members no punch joins, and whose server will
        // not carry them (a network that blocks it), meet through a member both
        // reach — the circuit end to end, sealed, the member reading nothing.
        // Members only: a server carries its own.
        librats::Relay::Config relay;
        relay.serve = true;
        relay.may_carry = [this](const PeerId& from, const PeerId& to) {
            return !is_server(from) && !is_server(to);
        };
        // A call lasts as long as it lasts, as at a server: two members no punch
        // joins have no other way, and would lose each other at the hour. Nothing
        // is forgotten here — the room's node, and what it carries, goes as its
        // member leaves.
        relay.max_circuit_duration = std::chrono::seconds(0);
        node_.add_subsystem(std::make_unique<librats::Relay>(std::move(relay)));
    }
    if (config_.mesh) {
        librats::PeerExchange::Config exchange;
        exchange.introduce_requesters = true;
        node_.add_subsystem(std::make_unique<librats::PeerExchange>(exchange));
    }
    // A peer lost is dialed again where it was, as it dials this side: a
    // member whose network went for longer than a link keeps quiet for
    // (lost_after) comes back by itself.
    const bool redials = config_.redial_for > Duration::zero();
    if (redials) {
        librats::ReconnectionService::Config redial;
        redial.persist_discovered = false;  // only the lost
        redial.startup_targets = 0;
        redial.max_backoff = std::chrono::seconds(8);
        redial.lost_for = std::chrono::duration_cast<std::chrono::milliseconds>(config_.redial_for);
        auto* reconnect =
            node_.add_subsystem(std::make_unique<librats::ReconnectionService>(redial));
        reconnect->on_given_up([this](const PeerId& peer) {
            bool was_away = false;
            {
                std::lock_guard lock(members_mutex_);
                was_away = away_.erase(peer) > 0;
                if (was_away) said_.erase(peer);
            }
            if (was_away) {
                LOG_INFO("call", peer.short_hex() << " did not come back");
                notify(handlers_.left, peer);
            }
        });
    }
    node_.on_peer_connected([this](const librats::Peer& peer) {
        if (is_server(peer.id())) {
            if (config_.managed_room) {
                media_->admit(peer.id());
                session().recognize_forwarder(peer.id());
            }
            return;
        }
        if (!media_->admitted(peer.id())) return;
        bool back = false;
        {
            std::lock_guard lock(members_mutex_);
            back = away_.erase(peer.id()) > 0;
        }
        LOG_INFO("call", peer.id().short_hex() << (back ? " is back" : " joined"));
        notify(handlers_.joined, peer.id());
    });
    node_.on_peer_disconnected([this, redials](const PeerId& peer, librats::CloseReason reason) {
        if (is_server(peer) || !media_->admitted(peer)) return;
        const bool lost = redials && librats::ReconnectionService::lost(reason);
        {
            std::lock_guard lock(members_mutex_);
            if (lost) {
                away_.insert(peer);
            } else {
                said_.erase(peer);
            }
        }
        LOG_INFO("call", peer.short_hex()
                             << (lost ? " lost (" : " left (") << librats::to_string(reason) << ")"
                             << (lost ? "; dialed again" : ""));
        if (files_) files_->left(peer);
        notify(lost ? handlers_.lost : handlers_.left, peer);
    });
}

Call::~Call() {
    closing_ = true;
    (void)stop_recording();
    speakers_.request_stop();
    if (speakers_.joinable()) speakers_.join();
    std::map<StreamId, std::shared_ptr<Published>> published;
    {
        std::lock_guard lock(publishing_);
        published.swap(published_);
    }
    for (auto& [stream, publisher] : published) publisher->stop();
    published.clear();
    {
        // Players stop outside the lock: their threads may be in a handler
        // that asks for stats.
        Playing<VideoPlayer> video;
        Playing<AudioPlayer> sound;
        std::map<PeerId, Member> members;
        Playing<DataPlayer> feed;
        std::unique_ptr<DataPlayer> ended_feed;
        std::lock_guard lock(playing_);
        video = std::move(video_);
        sound = std::move(sound_);
        members = std::move(members_);
        feed = std::move(feed_);
        ended_feed = std::move(ended_feed_);
    }
    node_.stop();
    // Nothing of the node calls it now.
    files_.reset();
}

const PeerId& Call::id() const noexcept { return node_.local_id(); }

uint16_t Call::port() const noexcept { return listens(config_) ? node_.listen_port() : 0; }

std::vector<std::string> Call::invites() const {
    std::vector<std::string> links;
    // A room is found by its secret, or one joined by peer id under that id:
    // its members announce themselves there too. With the servers it meets
    // at named, for whoever does not know them.
    if (const RoomSecret* room = dialed_room(config_)) {
        links.push_back(to_string(RatsLink{*room, config_.servers}));
    } else if (const PeerId* dialed = dialed_peer(config_); dialed && config_.mesh) {
        links.push_back(to_string(RatsLink{*dialed, config_.servers}));
    } else if (config_.discoverable && !dialed) {
        links.push_back(to_string(RatsLink{id(), config_.servers}));
    }
    const uint16_t listening = port();
    if (listening == 0) return links;

    const std::string& bound = config_.bind_address;
    std::vector<std::string> hosts;
    if (!bound.empty() && bound != "::" && bound != "0.0.0.0") {
        hosts.push_back(bound);
    } else {
        for (std::string& address : librats::network_utils::get_local_interface_addresses()) {
            if (!invitable(address) || (bound == "0.0.0.0" && is_ipv6(address)) ||
                std::ranges::find(hosts, address) != hosts.end()) {
                continue;
            }
            hosts.push_back(std::move(address));
        }
        std::ranges::stable_partition(hosts, [](const std::string& h) { return !is_ipv6(h); });
    }
    for (std::string& host : hosts) {
        links.push_back(to_string(RatsUrl{librats::HostEndpoint{std::move(host), listening}}));
    }
    return links;
}

std::vector<PeerId> Call::peers() const {
    std::vector<PeerId> peers = node_.connected_peers();
    std::erase_if(
        peers, [this](const PeerId& peer) { return is_server(peer) || !media_->admitted(peer); });
    return peers;
}

void Call::set_room_members(std::vector<PeerId> members) {
    if (!config_.managed_room) return;
    std::erase(members, id());
    for (const auto& [peer, announcements] : room_members_) {
        if (std::ranges::find(members, peer) != members.end()) continue;
        media_->dismiss(peer);
        std::lock_guard lock(members_mutex_);
        away_.erase(peer);
        said_.erase(peer);
    }
    std::erase_if(room_members_, [&members](const auto& entry) {
        return std::ranges::find(members, entry.first) == members.end();
    });
    const auto connected = node_.connected_peers();
    for (const PeerId& peer : members) {
        auto [entry, added] = room_members_.try_emplace(peer, 0);
        if (added) {
            media_->admit(peer);
        } else if (entry->second < 3 && std::ranges::find(connected, peer) != connected.end()) {
            // Members receive their first directory snapshots at different times.
            session().on_peer_rerouted(peer);
            ++entry->second;
        }
    }
    if (room_direct_) room_direct_->update_members(members);
}

std::vector<PeerId> Call::away() const {
    std::lock_guard lock(members_mutex_);
    return {away_.begin(), away_.end()};
}

bool Call::interrupted(const PeerId& peer, Duration after) const {
    {
        std::lock_guard lock(members_mutex_);
        if (away_.contains(peer)) return true;
    }
    const std::optional<librats::PathStats> path = node_.path_stats(peer);
    if (!path || path->unanswered_since == std::chrono::steady_clock::time_point{}) return false;
    return std::chrono::steady_clock::now() - path->unanswered_since >= after;
}

std::vector<PeerId> Call::servers() const {
    return rendezvous_ ? rendezvous_->servers() : std::vector<PeerId>{};
}

std::vector<librats::HostEndpoint> Call::known_servers() const { return known_servers_.all(); }

bool Call::is_server(const PeerId& peer) const {
    return rendezvous_ && rendezvous_->is_server(peer);
}

Result<void> Call::set_presence(const Presence& presence) {
    Presence told = presence;
    told.decodes = decodes_;
    told.identity = identity_;
    return session().set_presence(told);
}

std::optional<IdentityCard> Call::identity(const PeerId& peer) const {
    const std::optional<Presence> said = presence(peer);
    if (!said) return std::nullopt;
    std::lock_guard lock(members_mutex_);
    CheckedCard& checked = cards_[peer];
    if (checked.encoded != said->identity) {
        // A signature checked: some 0.1 ms, a phone's little core longer.
        checked.card = identity_of(said->identity, peer);
        checked.encoded = said->identity;
    }
    return checked.card;
}

std::optional<Presence> Call::presence(const PeerId& peer) const {
    if (std::optional<Presence> said = media_->session().presence(peer)) return said;
    std::lock_guard lock(members_mutex_);
    const auto said = said_.find(peer);
    return said != said_.end() ? std::optional(said->second) : std::nullopt;
}

std::optional<librats::PathStats> Call::path(const PeerId& peer) const {
    return node_.path_stats(peer);
}

bool Call::relayed(const PeerId& peer) const {
    const std::vector<librats::PeerInfo> peers = node_.peers();
    const auto info = std::ranges::find(peers, peer, &librats::PeerInfo::id);
    return info != peers.end() && info->transport == librats::TransportKind::Relay;
}

// ── What is said ────────────────────────────────────────────────────────────

Result<ChatMessage> Call::say(std::string text) { return say(std::move(text), {}); }

Result<ChatMessage> Call::say(std::string text, std::vector<SharedFile> files) {
    if (!files.empty() && !files_) return fail(Errc::Unavailable);
    // Kept before they are told of: a member may ask as the message comes.
    std::vector<ChatAttachment> attachments;
    attachments.reserve(files.size());
    for (SharedFile& file : files) {
        files_->keep(file.attachment.id, std::move(file.path));
        attachments.push_back(std::move(file.attachment));
    }
    const auto now = std::chrono::floor<WallTime::duration>(std::chrono::system_clock::now());
    return session().say(std::move(text), now, std::move(attachments));
}

std::vector<ChatMessage> Call::chat() const { return media_->session().chat(); }

Result<void> Call::fetch_file(const ChatAttachment& file, const PeerId& first) {
    if (!files_) return fail(Errc::Unavailable);
    files_->fetch(file, first);
    return {};
}

void Call::stop_fetching(const FileId& id) {
    if (files_) files_->stop(id);
}

void Call::keep_file(const FileId& id, std::string path) {
    if (files_) files_->keep(id, std::move(path));
}

std::optional<std::string> Call::file(const FileId& id) const {
    return files_ ? files_->path(id) : std::nullopt;
}

MediaSession& Call::session() noexcept { return media_->session(); }

SessionHandlers Call::session_handlers() {
    return SessionHandlers{
        .stream_announced = [this](const PeerId& peer,
                                   const StreamDescription& d) { announced(peer, d); },
        .stream_withdrawn = [this](const PeerId& peer, StreamId s) { withdrawn(peer, s); },
        .frame_received = [this](const PeerId& peer,
                                 EncodedFrame frame) { received(peer, std::move(frame)); },
        .keyframe_needed =
            [this](StreamId stream) {
                std::lock_guard lock(publishing_);
                if (const auto it = published_.find(stream); it != published_.end()) {
                    it->second->request_keyframe();
                }
            },
        .bitrate_changed =
            [this](StreamId stream, uint32_t bits_per_second) {
                std::lock_guard lock(publishing_);
                if (const auto it = published_.find(stream); it != published_.end()) {
                    it->second->set_bitrate(bits_per_second);
                }
            },
        .presence_changed =
            [this](const PeerId& peer, const Presence& presence) {
                bool renamed = false;
                {
                    std::lock_guard lock(members_mutex_);
                    Presence& was = said_[peer];
                    renamed = was.name != presence.name;
                    was = presence;
                }
                // The name alone: muting and deafening come and go too often.
                if (renamed)
                    LOG_INFO("call", peer.short_hex() << " is \"" << presence.name << "\"");
                notify(handlers_.presence, peer, presence);
            },
        .said = [this](const ChatMessage& message) { notify(handlers_.said, message); },
        .file_asked =
            [this](const PeerId& peer, const FileId& id) {
                if (files_) {
                    files_->asked(peer, id);
                } else {
                    session().no_file(peer, id);
                }
            },
        .no_file =
            [this](const PeerId& peer, const FileId& id) {
                if (files_) files_->none(peer, id);
            },
    };
}

// ── What this side sends ────────────────────────────────────────────────────

Result<VideoPublisher*> Call::publish(std::unique_ptr<VideoSource> source,
                                      VideoPublisherConfig config) {
    return add<VideoSource, VideoPublisher>(std::move(source), std::move(config));
}

Result<AudioPublisher*> Call::publish(std::unique_ptr<AudioSource> source,
                                      AudioPublisherConfig config) {
    return add<AudioSource, AudioPublisher>(std::move(source), std::move(config));
}

Result<DataPublisher*> Call::publish(std::unique_ptr<TsInput> input, DataPublisherConfig config) {
    return add<TsInput, DataPublisher>(std::move(input), std::move(config));
}

template <typename Source, typename Publisher, typename Config>
Result<Publisher*> Call::add(std::unique_ptr<Source> source, Config config) {
    if (!source) return fail(Errc::InvalidArgument);
    const StreamId stream = config.stream;
    if constexpr (requires { config.sent; }) {
        // What this side sends, for a recording too.
        config.sent = [this, before = std::move(config.sent)](const StreamDescription& description,
                                                              const FrameInfo& info,
                                                              std::span<const uint8_t> payload) {
            if (before) before(description, info, payload);
            sent(description, info, payload);
        };
    }
    auto published = std::make_shared<PublishedAs<Source, Publisher>>(std::move(source), session(),
                                                                      std::move(config));
    const std::string label = published->label;
    const bool screen = published->screen;
    Publisher& publisher = published->publisher;
    Source& input = *published->source;
    {
        std::lock_guard lock(publishing_);
        if (!published_.try_emplace(stream, std::move(published)).second) {
            return fail(Errc::InvalidArgument);
        }
    }
    if (screen) ++screens_;
    const Result<void> started = publisher.start(input, [this, stream,
                                                         label](Result<void> outcome) {
        if (outcome) {
            LOG_INFO("call", label << " " << stream << " ended");
        } else {
            LOG_WARN("call", label << " " << stream << " failed: " << to_string(outcome.error()));
        }
        notify(handlers_.source_ended, stream, outcome);
    });
    if (!started) {
        LOG_WARN("call",
                 "cannot send " << label << " " << stream << ": " << to_string(started.error()));
        unpublish(stream);
        return fail(started.error());
    }
    LOG_INFO("call", "sending " << label << " " << stream);
    return &publisher;
}

Result<void> Call::switch_source(StreamId stream, std::unique_ptr<VideoSource> source) {
    if (!source) return fail(Errc::InvalidArgument);
    std::shared_ptr<Published> published;
    {
        std::lock_guard lock(publishing_);
        const auto it = published_.find(stream);
        if (it == published_.end()) return fail(Errc::InvalidArgument);
        published = it->second;
    }
    // Starting a source takes a moment: not under the lock the network's
    // keyframe requests and bitrates take.
    if (Result<void> switched = published->switch_source(source); !switched) {
        LOG_WARN("call", "cannot switch " << published->label << " " << stream << ": "
                                          << to_string(switched.error()));
        return switched;
    }
    LOG_INFO("call", "sending " << published->label << " " << stream << " from another source");
    return {};  // the one before goes with `source`, stopped
}

Result<void> Call::set_video_size(StreamId stream, uint32_t max_lines, bool adapt) {
    std::shared_ptr<Published> published;
    {
        std::lock_guard lock(publishing_);
        const auto it = published_.find(stream);
        if (it == published_.end()) return fail(Errc::InvalidArgument);
        published = it->second;
    }
    return published->set_size(max_lines, adapt);
}

Result<void> Call::set_video_cadence(StreamId stream, VideoCadence cadence,
                                     VideoPublisher::EndHandler completed) {
    std::lock_guard lock(publishing_);
    const auto it = published_.find(stream);
    if (it == published_.end()) return fail(Errc::InvalidArgument);
    return it->second->set_cadence(cadence, std::move(completed));
}

void Call::unpublish(StreamId stream) {
    std::shared_ptr<Published> published;
    {
        std::lock_guard lock(publishing_);
        const auto it = published_.find(stream);
        if (it == published_.end()) return;
        published = std::move(it->second);
        published_.erase(it);
    }
    LOG_INFO("call", "no longer sending " << published->label << " " << stream);
    if (published->screen) --screens_;
    published->stop();
}

std::vector<SentStreamStats> Call::sent_stats() const {
    std::vector<SentStreamStats> sent;
    std::lock_guard lock(publishing_);
    sent.reserve(published_.size());
    for (const auto& [stream, published] : published_) {
        sent.push_back({stream, published->label, published->stats(),
                        media_->session().outgoing_stats(stream).value_or(OutgoingStreamStats{})});
    }
    return sent;
}

// ── Recording ───────────────────────────────────────────────────────────────

Result<void> Call::record(RecorderConfig config, std::unique_ptr<VideoSource> source) {
    std::lock_guard lifecycle(recording_lifecycle_);
    if (recorder()) return fail(Errc::InvalidArgument);
    const bool mixed_audio = !config.video_only && !config.game_audio_only;
    const bool voice_only = config.voice_only;
    config.keyframe_needed = [this](const PeerId& peer, StreamId stream) {
        ask_keyframe(peer, stream);
    };
    Result<std::unique_ptr<Recorder>> started =
        Recorder::start(std::move(config), SteadyClock::instance(), std::move(source));
    if (!started) {
        LOG_WARN("call", "cannot record: " << to_string(started.error()));
        return fail(started.error());
    }
    std::shared_ptr<Recorder> recording = std::move(*started);
    {
        std::lock_guard lock(recording_);
        recorder_ = recording;
    }
    if (mixer_ && mixed_audio) {
        mixer_->set_tap([recording, format = config_.playback.sound->format()](
                            std::span<const float> out,
                            Timestamp play_time) { recording->heard(out, format, play_time); },
                        voice_only);
    }
    // The pictures begin with a keyframe: asked for now, not as they come.
    {
        std::lock_guard lock(publishing_);
        for (const auto& [stream, published] : published_) {
            if (published->screen) published->request_keyframe();
        }
    }
    std::lock_guard lock(playing_);
    if (video_) session().request_keyframe(video_.player->peer(), video_.description.id);
    return {};
}

Result<void> Call::stop_recording() {
    std::lock_guard lifecycle(recording_lifecycle_);
    std::shared_ptr<Recorder> recording;
    {
        std::lock_guard lock(recording_);
        recording = std::move(recorder_);
    }
    if (!recording) return {};
    if (mixer_) mixer_->set_tap({});
    return recording->stop();
}

std::optional<RecorderStats> Call::recording() const {
    const std::shared_ptr<Recorder> recording = recorder();
    if (!recording) return std::nullopt;
    return recording->stats();
}

std::shared_ptr<Recorder> Call::recorder() const {
    std::lock_guard lock(recording_);
    return recorder_;
}

void Call::sent(const StreamDescription& description, const FrameInfo& info,
                std::span<const uint8_t> payload) {
    const std::shared_ptr<Recorder> recording = recorder();
    if (!recording) return;
    if (description.kind() == MediaKind::Video && description.label != kCameraLabel &&
        recording->takes_stream_video()) {
        recording->picture(id(), description, info, Buffer::copy_of(payload), info.capture_time);
    } else if (description.kind() == MediaKind::Audio &&
               (!recording->game_audio_only() || description.id == kScreenSoundStream) &&
               (!recording->voice_only() || description.label == kVoiceLabel)) {
        recording->sound(description, info, Buffer::copy_of(payload));
    }
}

void Call::ask_keyframe(const PeerId& peer, StreamId stream) {
    if (peer == id()) {
        std::lock_guard lock(publishing_);
        if (const auto it = published_.find(stream); it != published_.end()) {
            it->second->request_keyframe();
        }
    } else {
        session().request_keyframe(peer, stream);
    }
}

}  // namespace ratcast
