#include "media/call_pictures.h"

#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMetaObject>
#include <QStandardPaths>
#include <QVariantMap>
#ifdef Q_OS_ANDROID
#include <QPermissions>
#endif

#include <algorithm>
#include <filesystem>
#include <iterator>
#include <map>
#include <mutex>
#include <string>
#include <utility>

#include "librats/util/logger.h"

namespace ratcast::app {
namespace {

QString describe(Errc error) { return QString::fromLatin1(to_string(error)); }

QString id_of(const PeerId& peer) { return QString::fromStdString(peer.to_hex()); }

/// `name` as a presence may carry it: whitespace runs made one space, control
/// characters dropped, and cut to whole characters within kMaxNameSize bytes.
std::string presence_name(const QString& name) {
    QString kept;
    for (const QChar c : name.simplified()) {
        if (c.category() != QChar::Other_Control) kept += c;
    }
    while (kept.toUtf8().size() > qsizetype(Presence::kMaxNameSize)) {
        kept.chop(kept.back().isLowSurrogate() ? 2 : 1);  // a whole pair, never half
    }
    return kept.toStdString();
}

/// The login name of the user running this.
QString user_name() {
    QString name = qEnvironmentVariable("USER");
    if (name.isEmpty()) name = qEnvironmentVariable("USERNAME");  // Windows
    return name;
}

}  // namespace

/// Where each member's camera goes, by member id: asked by a camera's player
/// as it starts, set by QML as it shows one, whichever comes first.
struct CallController::Cameras {
    std::mutex mutex;
    std::map<QString, std::shared_ptr<Pictures>> by_member;

    std::shared_ptr<Pictures> of(const QString& id) {
        std::lock_guard lock(mutex);
        std::shared_ptr<Pictures>& pictures = by_member[id];
        if (!pictures) pictures = std::make_shared<Pictures>();
        return pictures;
    }
    void clear() {
        std::lock_guard lock(mutex);
        by_member.clear();
    }
};

QString data_folder() {
#ifdef Q_OS_ANDROID
    // The application's own storage: the shared one (Generic) asks the user.
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
#else
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) +
           QLatin1Char('/') + QCoreApplication::applicationName();
#endif
}

void forget_rooms_nodes(const QString& data) {
    const std::filesystem::path folder(data.toStdString());
    std::error_code ignored;
    for (const char* file : {"identity.key", "dht_routing.json", "dht_routing_v6.json"})
        std::filesystem::remove(folder / file, ignored);
    std::filesystem::remove_all(folder / "guest", ignored);
}

CallController::Environment CallController::Environment::system() {
    Environment environment;
    environment.name = user_name();
    environment.server = QStringLiteral(RATCAST_DEFAULT_SERVER);
    environment.call.discoverable = true;
    environment.call.playback.most_cameras = kMostCameras;
    // The views draw pictures in GPU memory where they are (Android's).
    environment.call.playback.video.gpu = true;
    environment.call.lost_after = kLostAfter;
    environment.call.chosen_servers = kChosenServers;
    // One list for every room, the home node's too: each room's node keeps
    // nothing else (start()).
    environment.call.known_servers_file =
        (std::filesystem::path(data_folder().toStdString()) / KnownServers::kFile).string();
    environment.open_share = [](const ScreenShareConfig& config, std::stop_token cancel) {
        return open_screen_share(config, std::move(cancel));
    };
    environment.open_speaker = [format = environment.voice.speaker](const std::string& device) {
        Result<std::unique_ptr<AudioOutput>> speaker =
            open_audio_output({.format = format, .device = device, .call = true});
        return speaker ? std::move(*speaker) : nullptr;
    };
    environment.open_microphone = [format =
                                       environment.voice.microphone](const std::string& device) {
        Result<std::unique_ptr<AudioSource>> microphone =
            open_audio_capture({.format = format, .device = device, .call = true});
        return microphone ? std::move(*microphone) : nullptr;
    };
    environment.open_camera = [](const std::string& device) -> std::unique_ptr<VideoSource> {
        CameraOptions options = call_camera_options();
        options.id = device;
        Result<std::unique_ptr<VideoSource>> camera = ratcast::open_camera(options);
        return camera ? std::move(*camera) : nullptr;
    };
    environment.open_system_sound = [format =
                                         environment.voice.speaker](const std::string& device) {
        Result<std::unique_ptr<AudioSource>> sound = open_audio_capture(
            {.format = format, .source = AudioCaptureSource::SystemSound, .device = device});
        return sound ? std::move(*sound) : nullptr;
    };
    // None listed is no reason to say so: the defaults are there all the same.
    environment.list_microphones = list_audio_inputs;
    environment.list_speakers = list_audio_outputs;
    environment.list_cameras = ratcast::list_cameras;
    environment.keep_screen_awake = [] { return ratcast::keep_screen_awake("Watching a share"); };
    environment.enter_call = [] { return ratcast::enter_call(); };
#ifdef Q_OS_ANDROID
    // Asked of the user here; desktops ask as the microphone opens, or not.
    environment.ask_microphone = [](std::function<void(bool)> allowed) {
        const QMicrophonePermission microphone;
        if (qApp->checkPermission(microphone) == Qt::PermissionStatus::Granted) {
            allowed(true);
            return;
        }
        qApp->requestPermission(microphone, qApp,
                                [allowed = std::move(allowed)](const QPermission& answer) {
                                    allowed(answer.status() == Qt::PermissionStatus::Granted);
                                });
    };
    environment.ask_camera = [](std::function<void(bool)> allowed) {
        const QCameraPermission camera;
        if (qApp->checkPermission(camera) == Qt::PermissionStatus::Granted) {
            allowed(true);
            return;
        }
        qApp->requestPermission(camera, qApp,
                                [allowed = std::move(allowed)](const QPermission& answer) {
                                    allowed(answer.status() == Qt::PermissionStatus::Granted);
                                });
    };
#endif
    environment.settings = [] { return std::make_unique<QSettings>(); };
    environment.call.files_dir =
        (QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/chat"))
            .toStdString();
    environment.downloads = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    environment.videos = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    environment.music = QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
    return environment;
}

CallController::CallController(QObject* parent)
    : QObject(parent),
      environment_(Environment::system()),
      name_(environment_.name),
      server_(environment_.server),
      pictures_(std::make_shared<Pictures>()),
      preview_pictures_(std::make_shared<Pictures>()),
      cameras_(std::make_shared<Cameras>()) {
    levels_.setInterval(100);
    connect(&levels_, &QTimer::timeout, this, [this] {
        update_levels();
        update_members();
    });
    reporting_.setInterval(1000);
    connect(&reporting_, &QTimer::timeout, this, &CallController::update_stats);
    connect(&printing_, &QTimer::timeout, this, &CallController::print_stats);
    logging_.setInterval(std::chrono::milliseconds(kLogStatsEvery));
    connect(&logging_, &QTimer::timeout, this, &CallController::log_stats);
    recording_timer_.setInterval(1000);
    connect(&recording_timer_, &QTimer::timeout, this, &CallController::update_recording);
    load_hearing();
    load_devices();
    load_recent();
    load_share_settings();
}

CallController::~CallController() {
    for (const DraftFile& file : draft_) *file.stop = true;
    files_pool_.waitForDone();
    // Closed in a room: the way back kept all the same.
    if (call_) remember_room();
    ++generation_;
    dialog_.request_stop();
    if (dialog_.joinable()) dialog_.join();
    monitor_.reset();
    printer_.reset();
    logger_.reset();
    call_.reset();
    speaker_.reset();
    voice_.reset();
}

void CallController::setEnvironment(Environment environment) {
    environment_ = std::move(environment);
    setName(environment_.name);
    setServer(environment_.server);
    load_hearing();
    load_devices();
    load_recent();
    load_share_settings();
}

bool CallController::attach(QPointer<VideoView>& slot, Pictures& pictures, VideoView* view) {
    if (view == slot) return false;
    slot = view;
    pictures.set(view ? view->sink() : VideoView::Sink{});
    return true;
}

void CallController::setVideo(VideoView* video) {
    if (attach(video_, *pictures_, video)) Q_EMIT videoChanged();
}

void CallController::setObsVideo(VideoView* view) {
    if (view == obs_video_) return;
    pictures_->set_mirror(view ? view->sink() : VideoView::Sink{});
    if (obs_video_) obs_video_->clear();
    obs_video_ = view;
    Q_EMIT obsVideoChanged();
}

void CallController::setPreview(VideoView* view) {
    if (attach(preview_, *preview_pictures_, view)) Q_EMIT previewChanged();
}

void CallController::setCameraView(const QString& id, VideoView* view) {
    QPointer<VideoView>& slot = camera_views_[id];
    attach(slot, *cameras_->of(id), view);
    if (!view) camera_views_.remove(id);
}

// ── In and out of a room ────────────────────────────────────────────────────

void CallController::setServer(const QString& server) {
    if (server == server_) return;
    server_ = server;
    Q_EMIT serverChanged();
}

bool CallController::meet_at_server(CallConfig& config) {
    const std::string server = server_.trimmed().toStdString();
    if (server.empty()) return true;
    const std::optional<librats::HostEndpoint> parsed = parse_server(server);
    if (!parsed) {
        set_notice(tr("'%1' is no server: HOST or HOST:PORT, please.").arg(server_.trimmed()));
        return false;
    }
    if (std::ranges::find(config.servers, *parsed) == config.servers.end())
        config.servers.push_back(*parsed);
    return true;
}

void CallController::create() {
    if (state_ != State::Idle) return;
    CallConfig config = environment_.call;
    // Made once: a secret of its own, met under by whoever is given it — the
    // next room another, this one's link no way into it.
    config.discoverable = false;
    config.dial = RoomSecret::random();
    if (!meet_at_server(config)) return;
    LOG_INFO("app", "making a room");
    start(std::move(config), State::InRoom);
}

void CallController::join(const QString& link) {
    if (state_ != State::Idle) return;
    const std::string text = link.trimmed().toStdString();
    if (parse_group_link(text)) {
        if (!people_ || !people_->people()) {
            set_notice(tr("Groups are not reachable: the network did not start."));
            return;
        }
        const Result<Group> joined = people_->people()->join_group(text);
        if (joined) enter(QString::fromStdString(joined->id.to_hex()));
        return;
    }
    openSpectateRoom(link, false);
}

void CallController::enter(const QString& group) {
    if (!people_ || !people_->people()) return;
    if (state_ != State::Idle && group == group_) return;  // there already
    const std::optional<GroupId> id = GroupId::from_hex(group.toStdString());
    const std::optional<Group> found = id ? people_->people()->group(*id) : std::nullopt;
    if (!found) {
        set_notice(tr("That group is not one of yours."));
        return;
    }
    if (state_ != State::Idle) end();
    LOG_INFO("app", "into the room of group " << id->tag());
    // A room like any other, its secret the group's.
    CallConfig config = environment_.call;
    config.discoverable = false;
    config.dial = found->room;
    if (!meet_at_server(config)) return;
    group_ = group;
    group_link_ = QString::fromStdString(found->link);
    Q_EMIT groupChanged();
    start(std::move(config), State::InRoom);
}

bool CallController::isRoomLink(const QString& link) const {
    const std::string text = link.trimmed().toStdString();
    return parse_group_link(text).has_value() || parse_rats_link(text).has_value();
}

bool CallController::isThisRoom(const QString& link) const {
    if (state_ == State::Idle) return false;
    const std::string text = link.trimmed().toStdString();
    if (const std::optional<GroupLink> group = parse_group_link(text))
        return QString::fromStdString(group->group.to_hex()) == group_;
    const std::optional<RatsLink> url = parse_rats_link(text);
    if (!url) return false;
    if (room_ && *room_ == url->url) return true;
    // Its other ways in: by address, on a network with no server.
    return std::ranges::any_of(invites_, [&](const QString& invite) {
        const std::optional<RatsLink> ours = parse_rats_link(invite.toStdString());
        return ours && ours->url == url->url;
    });
}

void CallController::joinInstead(const QString& link) {
    if (!isRoomLink(link)) return;
    if (state_ != State::Idle) end();
    join(link);
}

void CallController::start(CallConfig config, State state) {
    room_ = config.dial;
    // The way back, kept as it is left: the room's own link — its secret, or
    // the member's dialed, with the servers it is met at; a group's never.
    room_link_ = room_ && group_link_.isEmpty()
                     ? QString::fromStdString(to_web_link(RatsLink{*room_, config.servers}))
                     : QString();
    set_notice({});
    chat_.clear();
    clear_files();
    told_hearing_.clear();
    // The room's node is one of a moment: a new peer id each room and nothing
    // kept, so that no room is tied to another by it. Its DHT starts from the
    // contacts of the home node's, which runs all along. Certified as the
    // person's: those in it know whose it is by its card.
    config.data_dir.clear();
    if (people_ && people_->people()) {
        config.dht_seed_dir = people_->people()->home_dir();
        config.identity = [people = people_->people()](const PeerId& node) {
            return people->card(node);
        };
    }
    const uint64_t generation = ++generation_;
    // Told first: the call's sound goes where the call is routed.
    in_call_ = environment_.enter_call ? environment_.enter_call() : nullptr;
    heard_ = false;
    voice_ = std::make_unique<VoiceChannel>(environment_.voice);
    std::unique_ptr<AudioOutput> device =
        environment_.open_speaker ? environment_.open_speaker(chosen_id(Speaker)) : nullptr;
    speaker_ =
        device ? std::make_unique<SwitchableOutput>(voice_->speaker(std::move(device))) : nullptr;
    apply_voice();

    config.mesh = true;  // whoever joins meets everyone
    config.playback.pictures = [pictures = pictures_](VideoFrame picture) {
        (*pictures)(std::move(picture));
    };
    config.playback.cameras = [cameras = cameras_](const PeerId& peer) -> VideoPlayer::Sink {
        return [pictures = cameras->of(id_of(peer))](VideoFrame picture) {
            (*pictures)(std::move(picture));
        };
    };
    config.playback.sound = speaker_.get();
    config.playback.voice_volume = static_cast<float>(game_companion_ ? room_voice_volume_ : 1.0);
    if (game_companion_) config.playback.voice_min_delay = std::chrono::milliseconds(40);
    Result<std::unique_ptr<Call>> started = Call::start(std::move(config), handlers(generation));
    if (!started) {
        end(tr("The call cannot start (%1).").arg(describe(started.error())));
        return;
    }
    call_ = std::move(*started);
    if (people_ && people_->people())
        chat_.know(call_->id(), QString::fromStdString(people_->people()->person().tag()));
    const auto named = [this](Device device) { return device_name(device); };
    LOG_INFO("app", "microphone " << named(Microphone) << ", speaker " << named(Speaker)
                                  << ", camera " << named(Camera));
    if (!game_companion_) {
        for (auto it = hearing_.cbegin(); it != hearing_.cend(); ++it)
            tell_hearing(it.key(), it.value());
    }
    call_->set_share_volume(float(share_volume_));
    // As web links: clickable wherever they are sent (rats_url.h). A
    // group's room is given as the group: its link in place of the room's.
    if (!group_link_.isEmpty()) invites_.push_back(group_link_);
    for (const std::string& invite : call_->invites()) {
        const std::optional<RatsLink> link = parse_rats_link(invite);
        if (!group_link_.isEmpty() && link && std::holds_alternative<RoomSecret>(link->url))
            continue;
        invites_.push_back(QString::fromStdString(link ? to_web_link(*link) : invite));
    }
    Q_EMIT invitesChanged();
    set_state(state);
    tell_presence();
    start_monitoring();
    talk();
}

void CallController::leave() { end(); }

// ── The rooms left ──────────────────────────────────────────────────────────
//
// Kept in the settings as the array rooms/recent: link, names, left (ISO 8601,
// UTC).

namespace {

constexpr int kMostRecent = 3;
const QString kRecentArray = QStringLiteral("rooms/recent");
const QString kLink = QStringLiteral("link");
const QString kNames = QStringLiteral("names");
const QString kLeft = QStringLiteral("left");

/// The room a link leads to, to tell two links of one apart from others'.
std::optional<RatsUrl> room_of(const QString& link) {
    const std::optional<RatsLink> parsed = parse_rats_link(link.toStdString());
    if (!parsed) return std::nullopt;
    return parsed->url;
}

}  // namespace

void CallController::load_recent() {
    recent_.clear();
    if (environment_.settings) {
        const std::unique_ptr<QSettings> settings = environment_.settings();
        const int size = settings->beginReadArray(kRecentArray);
        for (int i = 0; i < size && recent_.size() < kMostRecent; ++i) {
            settings->setArrayIndex(i);
            const QString link = settings->value(kLink).toString();
            const QDateTime left =
                QDateTime::fromString(settings->value(kLeft).toString(), Qt::ISODate);
            if (!room_of(link) || !left.isValid()) continue;
            recent_.push_back(QVariantMap{
                {kLink, link}, {kNames, settings->value(kNames).toStringList()}, {kLeft, left}});
        }
        settings->endArray();
    }
    Q_EMIT recentRoomsChanged();
}

void CallController::save_recent() {
    Q_EMIT recentRoomsChanged();
    if (!environment_.settings) return;
    const std::unique_ptr<QSettings> settings = environment_.settings();
    settings->remove(kRecentArray);
    if (recent_.isEmpty()) return;
    settings->beginWriteArray(kRecentArray, int(recent_.size()));
    for (int i = 0; i < recent_.size(); ++i) {
        const QVariantMap room = recent_[i].toMap();
        settings->setArrayIndex(i);
        settings->setValue(kLink, room.value(kLink));
        settings->setValue(kNames, room.value(kNames));
        settings->setValue(kLeft, room.value(kLeft).toDateTime().toUTC().toString(Qt::ISODate));
    }
    settings->endArray();
}

void CallController::remember_room() {
    const QString link = std::exchange(room_link_, {});
    const QStringList names = std::exchange(seen_, {});
    const bool met = std::exchange(met_, false);
    if (link.isEmpty() || !met) return;
    const std::optional<RatsUrl> room = room_of(link);
    recent_.removeIf([&](const QVariant& kept) {
        return room_of(kept.toMap().value(kLink).toString()) == room;
    });
    recent_.prepend(
        QVariantMap{{kLink, link}, {kNames, names}, {kLeft, QDateTime::currentDateTimeUtc()}});
    while (recent_.size() > kMostRecent) recent_.removeLast();
    save_recent();
}

void CallController::forgetRoom(const QString& link) {
    const std::optional<RatsUrl> room = room_of(link);
    if (!room || recent_.removeIf([&](const QVariant& kept) {
            return room_of(kept.toMap().value(kLink).toString()) == room;
        }) == 0) {
        return;
    }
    save_recent();
}

void CallController::ring(const QString& person) {
    if (!people_ || !people_->ready()) return;
    if (state_ == State::Idle) create();
    if (state_ != State::InRoom || invites_.isEmpty()) return;
    // The first invite: by peer id, for the internet.
    if (!people_->ring(person, invites_.front())) set_notice(tr("That friend cannot be rung yet."));
}

void CallController::acceptRing(const QString& id) {
    if (!people_) return;
    const QString room = people_->answerRing(id, true);
    if (!room.isEmpty()) joinInstead(room);
}

void CallController::end(QString notice) {
    if (call_) LOG_INFO("app", "leaving the room");
    finish_recording();
    remember_room();
    // A friend rung to the room it leaves stops ringing.
    if (people_ && people_->ringing().size() > 0) people_->hangUp();
    ++generation_;
    dialog_.request_stop();
    if (dialog_.joinable()) dialog_.join();
    levels_.stop();
    stop_monitoring();
    call_.reset();
    speaker_.reset();
    voice_.reset();
    in_call_.reset();
    heard_ = false;
    game_process_ = 0;
    game_record_window_ = 0;
    if (std::exchange(game_sound_, false)) Q_EMIT gameSoundChanged();
    cameras_->clear();
    for (const QPointer<VideoView>& view : std::as_const(camera_views_)) {
        if (view) view->clear();
    }
    if (video_) video_->clear();
    if (obs_video_) obs_video_->clear();
    if (preview_) preview_->clear();
    if (share_preview_view_) share_preview_view_->clear();
    share_preview_.reset();
    clear_draft();
    update_levels();
    update_members();
    set_choosing(false);
    set_sharing(false);
    set_watching({});
    if (!invites_.isEmpty()) {
        invites_.clear();
        Q_EMIT invitesChanged();
    }
    group_link_.clear();
    room_.reset();
    if (!group_.isEmpty()) {
        group_.clear();
        Q_EMIT groupChanged();
    }
    set_notice(std::move(notice));
    set_state(State::Idle);
}

// ── Talking ─────────────────────────────────────────────────────────────────

void CallController::talk() {
    levels_.start();
    const auto heard = [this] {
        heard_ = true;
        start_microphone();
    };
    if (!environment_.ask_microphone) {
        if (camera_) start_camera();
        heard();
        return;
    }
    environment_.ask_microphone([self = QPointer(this), generation = generation_,
                                 heard](bool allowed) {
        if (!self || self->generation_ != generation) return;
        // The camera's leave asked for after: Android asks one at a time.
        if (self->camera_) self->start_camera();
        if (!allowed) {
            self->set_notice(tr("The microphone is not allowed: the others will not hear you."));
            return;
        }
        // Heard with the app in the background as well, from now on.
        if (self->in_call_) self->in_call_->update();
        heard();
    });
}

void CallController::start_microphone() {
    if (!heard_ || (game_companion_ && muted_)) return;
    std::unique_ptr<AudioSource> device = environment_.open_microphone
                                              ? environment_.open_microphone(chosen_id(Microphone))
                                              : nullptr;
    // Not heard is no reason to leave: said, and the room goes on.
    if (!device) {
        set_notice(tr("There is no microphone: the others will not hear you."));
        return;
    }
    std::unique_ptr<AudioSource> echo = environment_.open_system_sound
                                            ? environment_.open_system_sound(chosen_id(Speaker))
                                            : nullptr;
    if (Result<AudioPublisher*> published =
            publish_voice(*call_, voice_->microphone(std::move(device), std::move(echo)));
        !published) {
        set_notice(tr("The microphone cannot be used (%1).").arg(describe(published.error())));
    }
}

void CallController::setMuted(bool muted) {
    if (muted == muted_) return;
    muted_ = muted;
    Q_EMIT mutedChanged();
    apply_voice();
    if (game_companion_ && call_) {
        if (muted_)
            call_->unpublish(kVoiceStream);
        else
            start_microphone();
    }
}

void CallController::setDeafened(bool deafened) {
    if (deafened == deafened_) return;
    deafened_ = deafened;
    Q_EMIT deafenedChanged();
    apply_voice();
}

void CallController::setShareVolume(double volume) {
    volume = volume > 0.0 ? std::min(volume, game_companion_ ? 1.0 : kMaxVolume) : 0.0;
    if (volume == share_volume_) return;
    share_volume_ = volume;
    Q_EMIT shareVolumeChanged();
    if (call_) call_->set_share_volume(float(volume));
}

void CallController::setRoomVoiceVolume(double volume) {
    volume = volume > 0.0 ? std::min(volume, kMaxVolume) : 0.0;
    if (volume == room_voice_volume_) return;
    room_voice_volume_ = volume;
    if (call_ && game_companion_) call_->set_voice_volume(float(volume));
    Q_EMIT roomVoiceVolumeChanged();
}

void CallController::apply_voice() {
    if (voice_) {
        voice_->set_muted(muted_ || deafened_);
        voice_->set_deafened(deafened_);
    }
    update_levels();
    tell_presence();
}

void CallController::setName(const QString& name) {
    if (name == name_) return;
    name_ = name;
    Q_EMIT nameChanged();
    tell_presence();
}

void CallController::tell_presence() {
    if (!call_) return;
    // Valid by construction: presence_name() keeps only what may be told.
    (void)call_->set_presence(
        {.name = presence_name(name_), .muted = muted_ || deafened_, .deafened = deafened_});
}

void CallController::update_levels() {
    const bool speaking = voice_ && voice_->speaking();
    const float level = voice_ ? voice_->microphone_level() : 0.0f;
    if (level != microphone_level_) {
        microphone_level_ = level;
        Q_EMIT microphoneLevelChanged();
    }
    if (speaking == speaking_) return;
    speaking_ = speaking;
    Q_EMIT speakingChanged();
}

void CallController::update_members() {
    std::vector<Member> members;
    if (call_) {
        const std::vector<PeerId> speaking = call_->speaking();
        const std::vector<PeerId> shown = call_->cameras();
        const std::vector<OfferedStream> offered = call_->session().offered();
        const auto offers = [&](const PeerId& peer, bool camera) {
            return std::ranges::any_of(offered, [&](const OfferedStream& stream) {
                return stream.peer == peer && stream.description.kind() == MediaKind::Video &&
                       (stream.description.label == kCameraLabel) == camera;
            });
        };
        // The members lost are listed too, while they are dialed again.
        std::vector<PeerId> peers = call_->peers();
        std::ranges::copy(call_->away(), std::back_inserter(peers));
        std::sort(peers.begin(), peers.end());
        // Whose each is, and whether a friend or asked to be.
        People* people = people_ ? people_->people() : nullptr;
        std::optional<PersonId> self;
        std::vector<PersonId> asked;
        if (people) {
            self = people->person();
            for (const FriendRequest& request : people->requests())
                if (!request.incoming) asked.push_back(request.person);
        }
        for (const PeerId& peer : peers) {
            const Presence presence = call_->presence(peer).value_or(Presence{});
            const std::optional<IdentityCard> card = call_->identity(peer);
            const QString key = hearing_key(peer);
            const Hearing hearing = game_companion_ ? Hearing{} : hearing_.value(key);
            // How a person is heard follows them to whichever device they are on.
            if (const auto told = told_hearing_.find(peer);
                !game_companion_ && (told == told_hearing_.end() || told->second != hearing)) {
                call_->set_volume(peer, hearing.muted ? 0.0f : float(hearing_volume(hearing)));
                told_hearing_[peer] = hearing;
            }
            QString person;
            QString tag;
            bool is_friend = false;
            bool befriendable = false;
            if (card) {
                const PersonId& whose = card->certificate.person;
                person = QString::fromStdString(whose.to_hex());
                tag = QString::fromStdString(whose.tag());
                // What it says is shown as whose it is, after it goes too.
                chat_.know(peer, tag);
                if (people && whose != self) {
                    is_friend = people->is_friend(whose);
                    const bool has_secret =
                        std::ranges::any_of(card->request_secret, [](uint8_t b) { return b != 0; });
                    befriendable =
                        !is_friend && has_secret && std::ranges::find(asked, whose) == asked.end();
                }
            }
            met_ = true;
            if (!presence.name.empty()) {
                const QString name = QString::fromStdString(presence.name);
                if (!seen_.contains(name)) seen_.push_back(name);
            }
            members.push_back({
                .id = id_of(peer),
                .peer = QString::fromStdString(peer.short_hex()),
                .name = QString::fromStdString(presence.name),
                .muted = presence.muted,
                .deafened = presence.deafened,
                .speaking = std::ranges::find(speaking, peer) != speaking.end(),
                .camera = offers(peer, true),
                .camera_shown = std::ranges::find(shown, peer) != shown.end(),
                .sharing = offers(peer, false),
                .reconnecting = call_->interrupted(peer),
                .volume = hearing_volume(hearing),
                .muted_here = hearing.muted,
                .person = person,
                .tag = tag,
                .is_friend = is_friend,
                .befriendable = befriendable,
            });
        }
    }
    const int cameras = int(std::ranges::count_if(members, &Member::camera_shown));
    std::vector<std::pair<QString, QString>> departed;
    if (game_companion_ && call_ && state_ == State::InRoom) {
        for (const Member& previous : members_.members()) {
            if (std::ranges::none_of(
                    members, [&](const Member& member) { return member.id == previous.id; })) {
                departed.emplace_back(previous.id,
                                      previous.name.isEmpty() ? previous.peer : previous.name);
            }
        }
    }
    members_.set(std::move(members));
    for (const auto& [id, name] : departed) Q_EMIT memberDeparted(id, name);
    update_watched();
    if (cameras == cameras_on_) return;
    cameras_on_ = cameras;
    Q_EMIT camerasChanged();
}

void CallController::watch(const QString& id) {
    if (!call_) return;
    if (id.isEmpty()) {
        call_->watch(std::nullopt);
        return;
    }
    if (const std::optional<PeerId> peer = PeerId::from_hex(id.toStdString())) call_->watch(*peer);
}

void CallController::addFriend(const QString& id) {
    const std::optional<PeerId> peer = PeerId::from_hex(id.toStdString());
    if (!call_ || !peer || !people_ || !people_->people()) return;
    const std::optional<IdentityCard> card = call_->identity(*peer);
    if (!card) return;
    const Presence presence = call_->presence(*peer).value_or(Presence{});
    LOG_INFO("app", "asking " << card->certificate.person.tag() << " to be a friend");
    people_->add(*card, presence.name);
    update_members();
}

void CallController::setPeople(PeopleController* people) {
    if (people == people_) return;
    if (people_) disconnect(people_, nullptr, this, nullptr);
    people_ = people;
    if (people_) {
        // The person's name, the same on each of their devices.
        const auto follow = [this] {
            if (people_ && people_->ready()) setName(people_->name());
            tell_in_room();  // a home node started since
            update_members();
            follow_group();
        };
        connect(people_, &PeopleController::changed, this, follow);
        connect(people_, &PeopleController::ringNotice, this,
                [this](const QString& notice) { set_notice(notice); });
        follow();
    }
    Q_EMIT peopleChanged();
}

void CallController::copy(const QString& text) { QGuiApplication::clipboard()->setText(text); }

// ── The call's events ───────────────────────────────────────────────────────

CallHandlers CallController::handlers(uint64_t generation) {
    return CallHandlers{
        .joined =
            [this, generation](const PeerId&) {
                post(generation, [this] {
                    if (state_ == State::Joining) {
                        LOG_INFO("app", "in the room");
                        set_state(State::InRoom);
                    }
                    update_members();
                });
            },
        .left = [this,
                 generation](const PeerId&) { post(generation, [this] { update_members(); }); },
        .lost = [this,
                 generation](const PeerId&) { post(generation, [this] { update_members(); }); },
        .playing =
            [this, generation](const PeerId& peer, const StreamDescription& stream,
                               Result<void> outcome) {
                if (stream.kind() != MediaKind::Video && outcome) return;
                const QString label = QString::fromStdString(stream.label);
                const bool share = stream.label != kCameraLabel;
                post(generation, [this, id = id_of(peer), outcome, label, share] {
                    update_members();
                    if (!outcome) {
                        set_notice(tr("'%1' cannot be played (%2).")
                                       .arg(label, describe(outcome.error())));
                        return;
                    }
                    if (share) set_watching(id);
                });
            },
        .ended =
            [this, generation](const PeerId& peer, const StreamDescription& stream) {
                if (stream.kind() != MediaKind::Video) return;
                const bool share = stream.label != kCameraLabel;
                post(generation, [this, id = id_of(peer), share] {
                    update_members();
                    if (!share) {
                        if (const QPointer<VideoView> view = camera_views_.value(id)) view->clear();
                        return;
                    }
                    if (id != watching_) return;
                    if (video_) video_->clear();
                    if (obs_video_) obs_video_->clear();
                    set_watching({});
                });
            },
        .presence = [this, generation](
                        const PeerId&,
                        const Presence&) { post(generation, [this] { update_members(); }); },
        .said =
            [this, generation](const ChatMessage& message) {
                // This side's own too, said before it came back.
                post(generation, [this, message] {
                    chat_.add(message, message.author == call_->id());
                    follow_files(message);
                });
            },
        .file_progress =
            [this, generation](const FileId& id, uint64_t received, uint64_t) {
                post(generation, [this, id, received] {
                    chat_.set_file(id, {.status = ChatModel::FileState::Status::Fetching,
                                        .received = received});
                });
            },
        .file_fetched =
            [this, generation](const FileId& id, Result<std::string> path) {
                post(generation, [this, id, path] { fetched(id, path); });
            },
        .source_ended =
            [this, generation](StreamId stream, Result<void> outcome) {
                post(generation, [this, stream, outcome] {
                    if (stream == kCameraStream) {
                        camera_off(
                            outcome ? tr("The camera went.")
                                    : tr("The camera failed (%1).").arg(describe(outcome.error())));
                        return;
                    }
                    if (stream != kScreenStream && stream != kScreenSoundStream) return;
                    if (!sharing_) return;
                    if (game_companion_ && stream == kScreenSoundStream) {
                        if (std::exchange(game_sound_, false)) Q_EMIT gameSoundChanged();
                        set_notice(QStringLiteral("游戏声音已停止，画面仍在共享。"));
                        return;
                    }
                    // Either half gone is the share over: the desktop stopped it.
                    stop_share();
                    set_notice(outcome ? tr("Sharing stopped.")
                                       : tr("Sharing failed (%1).").arg(describe(outcome.error())));
                });
            },
    };
}

void CallController::post(uint64_t generation, std::function<void()> event) {
    QMetaObject::invokeMethod(
        this,
        [this, generation, event = std::move(event)] {
            if (generation == generation_) event();
        },
        Qt::QueuedConnection);
}

// ── State ───────────────────────────────────────────────────────────────────

void CallController::set_state(State state) {
    if (state == state_) return;
    state_ = state;
    tell_in_room();
    Q_EMIT stateChanged();
}

void CallController::tell_in_room() {
    // Friends see it (People::set_in_room()), while it is, and a group's
    // members met there catch each other up; those outside see who is there,
    // and who shares.
    if (!people_ || !people_->people()) return;
    const std::optional<GroupId> group = GroupId::from_hex(group_.toStdString());
    people_->people()->set_in_room(state_ == State::InRoom, group);
    people_->people()->set_sharing(sharing_);
}

void CallController::follow_group() {
    if (state_ != State::InRoom || group_.isEmpty() || !people_ || !people_->people()) return;
    const std::optional<GroupId> id = GroupId::from_hex(group_.toStdString());
    const std::optional<Group> found = id ? people_->people()->group(*id) : std::nullopt;
    if (!found || QString::fromStdString(found->link) == group_link_) return;
    LOG_INFO("app", "group " << id->tag() << "'s link was reset: into its new room");
    const QString group = group_;
    end();
    enter(group);
}

void CallController::set_notice(QString notice) {
    if (notice == notice_) return;
    // What the user is told went wrong, as they were told it.
    if (!notice.isEmpty()) LOG_WARN("app", notice.toStdString());
    notice_ = std::move(notice);
    Q_EMIT noticeChanged();
}

void CallController::set_watching(QString id) {
    if (id == watching_) return;
    watching_ = std::move(id);
    // Nobody touches anything while a film plays: the screen kept on.
    if (watching_.isEmpty()) {
        awake_.reset();
    } else if (!awake_ && environment_.keep_screen_awake) {
        awake_ = environment_.keep_screen_awake();
    }
    Q_EMIT watchingChanged();
    update_watched();
}

void CallController::update_watched() {
    QVariantMap watched;
    const std::vector<Member>& rows = members_.members();
    const auto it = std::ranges::find(rows, watching_, &Member::id);
    if (!watching_.isEmpty() && it != rows.end()) watched = members_.get(int(it - rows.begin()));
    if (watched == watched_) return;
    watched_ = std::move(watched);
    Q_EMIT watchedChanged();
}

}  // namespace ratcast::app
