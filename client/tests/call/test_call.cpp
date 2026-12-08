// Calls on loopback, between real librats nodes: each side sending and
// playing, a camera beside the screen, three in a call — everyone's voice and
// camera, the screen of whom one watches — a room where everyone meets
// everyone, two no link joins through a third, hanging up, streams withdrawn and offered again,
// sources that run out, the monitor's reports, and the invites a call hands out.

#include "call_fixture.h"
#include "ratcast/client/call_monitor.h"
#include "ratcast/client/camera.h"
#include "ratcast/client/screen_share.h"
#include "ratcast/client/voice.h"
#include "ratcast/session/media_service.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "ratcast/engine/pattern_source.h"
#include "ratcast/engine/tone_source.h"
#include "ratcast/engine/virtual_output.h"

#include "../../src/room_direct.h"
#include "../udp_path.h"

#include "librats/subsystems/hole_punch.h"
#include "librats/subsystems/relay.h"
#include "librats/subsystems/rendezvous.h"

using namespace ratcast;
using namespace ratcast::test;
using namespace std::chrono_literals;

namespace {

TEST(RoomDirectTest, AcceptsOnlyBoundedPublicCandidates) {
    const auto endpoints = decode_room_endpoints(
        "u 8.8.8.8:7700\nt 8.8.8.8:7701\nu [2606:4700::1111]:7700\n"
        "u [2606:4700::1111]:7700\n");
    ASSERT_EQ(endpoints.size(), 3u);
    EXPECT_TRUE(endpoints[0].address.ip.is_v4());
    EXPECT_EQ(endpoints[1].transport, librats::TransportKind::Tcp);
    EXPECT_TRUE(endpoints[2].address.ip.is_v6());
    for (const auto entry :
         {"u 192.168.0.1:7700\n", "u 100.64.0.1:7700\n", "u [::ffff:127.0.0.1]:7700\n",
          "u [fe80::1]:7700\n", "u [::1]:7700\n", "t 8.8.8.8:0\n", "u 8.8.8.8:7700",
          "u example.com:7700\n", "x 8.8.8.8:7700\n"}) {
        EXPECT_TRUE(decode_room_endpoints(entry).empty()) << entry;
    }
    std::string repeated;
    for (int i = 0; i < 5; ++i) repeated += "u 8.8.8.8:7700\n";
    EXPECT_TRUE(decode_room_endpoints(repeated).empty());
}

TEST(RoomDirectTest, BothFamiliesReachTheSameRoomAndCanRelayAcrossFamilies) {
    const auto key = RoomSecret::random();
    librats::NodeConfig server_config;
    server_config.listen_port = 0;
    server_config.bind_address = "::";
    server_config.protocol = config().protocol;
    librats::Node server(server_config);
    server.add_subsystem(
        std::make_unique<librats::Rendezvous>(librats::Rendezvous::Config{.serve = true}));
    librats::Relay::Config relay;
    relay.enable_client = false;
    relay.serve = true;
    server.add_subsystem(std::make_unique<librats::Relay>(relay));
    if (!server.start()) GTEST_SKIP() << "Dual-stack listener unavailable";
    const auto port = server.listen_port();
    CallConfig v4 = room(RatsUrl{key});
    v4.dht = false;
    v4.servers = {{"127.0.0.1", port}, {"::1", port}};
    CallConfig v6 = v4;
    v6.bind_address = "::1";
    auto first = Call::start(v4);
    auto second = Call::start(v6);
    ASSERT_TRUE(first);
    if (!second) GTEST_SKIP() << "IPv6 loopback unavailable";
    ASSERT_TRUE(wait_for(
        [&] { return (*first)->path(server.local_id()) && (*second)->path(server.local_id()); }));
    ASSERT_TRUE(wait_for(
        [&] { return (*first)->relayed((*second)->id()) && (*second)->relayed((*first)->id()); }));
    auto third = Call::start(v6);
    ASSERT_TRUE(third);
    ASSERT_TRUE(wait_for(
        [&] { return (*third)->path((*second)->id()) && !(*third)->relayed((*second)->id()); }));
}

TEST_F(CallTest, BothSidesSendAndPlayUntilOneHangsUp) {
    VideoEncoderConfig probe;
    probe.width = 320;
    probe.height = 240;
    if (!open_video_encoder(probe)) GTEST_SKIP() << "no AV1 encoder here";

    Side host;
    host.start(config());
    host.publish_pattern();
    host.publish_tone();
    Side guest;
    guest.start(config(RatsUrl{host.address()}));
    guest.publish_pattern();
    guest.publish_tone();

    // Each plays the other's pictures and sound.
    ASSERT_TRUE(wait_for([&] {
        return host.pictures() >= 30 && guest.pictures() >= 30 && host.heard() >= 50 &&
               guest.heard() >= 50;
    })) << "host "
        << host.pictures() << " pictures, " << host.heard() << " heard; guest " << guest.pictures()
        << " pictures, " << guest.heard() << " heard";
    for (Side* side : {&host, &guest}) {
        EXPECT_TRUE(side->told("joined"));
        EXPECT_TRUE(side->told("playing pattern"));
        EXPECT_TRUE(side->told("playing tone"));
        EXPECT_EQ((*side)->peers().size(), 1u);
        const std::optional<ReceivedVideoStats> video = (*side)->video_stats();
        ASSERT_TRUE(video);
        EXPECT_EQ(video->player.decode_errors, 0u);
        EXPECT_EQ(video->player.width, 320u);
        ASSERT_TRUE((*side)->sound_stats());
        EXPECT_GT((*side)->sync_stats().apart.count(), 0u) << "pictures measured against sound";
    }
    EXPECT_EQ(host->peers().front(), guest->id());
    EXPECT_TRUE(wait_for([&] {
        const auto path = guest->path(host->id());
        return path && path->valid;
    }));

    // Hanging up ends what the other side played.
    guest.hang_up();
    EXPECT_TRUE(wait_for([&] {
        return host.told("left") && host.told("ended pattern") && host.told("ended tone");
    })) << ::testing::PrintToString(host.events());
    EXPECT_FALSE(host->video_stats());
    EXPECT_FALSE(host->sound_stats());
}

TEST_F(CallTest, AMonitorReportsWhatGoesEachWay) {
    VideoEncoderConfig probe;
    probe.width = 320;
    probe.height = 240;
    if (!open_video_encoder(probe)) GTEST_SKIP() << "no AV1 encoder here";

    Side host;
    host.start(config());
    host.publish_pattern();
    host.publish_tone();
    Side guest;
    guest.start(config(RatsUrl{host.address()}));
    ASSERT_TRUE(wait_for([&] {
        const auto path = guest->path(host->id());
        return guest.pictures() >= 10 && guest.heard() >= 20 && path && path->valid;
    }));

    CallMonitor sending(*host);
    CallMonitor playing(*guest);
    const size_t before = guest.pictures();
    ASSERT_TRUE(wait_for([&] { return guest.pictures() >= before + 15; }));
    const CallReport sent = sending.report();
    const CallReport played = playing.report();

    // The host sends the pattern and the tone, by stream id, to one viewer.
    ASSERT_EQ(sent.sent.size(), 2u);
    const SentStreamReport& pattern = sent.sent[0];
    EXPECT_EQ(pattern.label, "pattern");
    EXPECT_EQ(pattern.kind, MediaKind::Video);
    EXPECT_EQ(pattern.width, 320u);
    EXPECT_EQ(pattern.viewers, 1u);
    EXPECT_GT(pattern.fps, 0);
    EXPECT_GT(pattern.bitrate, 0);
    EXPECT_FALSE(pattern.encoder.empty());
    EXPECT_EQ(sent.sent[1].label, "tone");
    EXPECT_GT(sent.sent[1].fps, 0);
    EXPECT_FALSE(sent.video);

    // The guest plays them, over its one path.
    EXPECT_TRUE(played.sent.empty());
    ASSERT_TRUE(played.video);
    EXPECT_EQ(played.video->width, 320u);
    EXPECT_GT(played.video->fps, 0);
    EXPECT_GT(played.video->bitrate, 0);
    EXPECT_GT(played.video->pace.intervals().count(), 0u);
    ASSERT_TRUE(played.sound);
    EXPECT_GT(played.sound->fps, 0);
    ASSERT_EQ(played.paths.size(), 1u);
    EXPECT_EQ(played.paths.front().peer, host->id());
    EXPECT_GT(played.paths.front().rtt, Duration{});
    const std::vector<std::string> lines = report_lines(played);
    EXPECT_EQ(lines.front().rfind("pictures", 0), 0u) << lines.front();
    EXPECT_EQ(lines.back().rfind("call", 0), 0u) << lines.back();
}

TEST_F(CallTest, EachSaysWhoItIs) {
    Side host;
    host.start(room(), false, false);
    ASSERT_TRUE(host->set_presence({"Ann"}));  // before anyone is there
    Side guest;
    guest.start(room(RatsUrl{host.address()}), false, false);
    ASSERT_TRUE(wait_for([&] { return guest.told("presence Ann"); }));
    EXPECT_EQ(guest->presence(host->id()), Presence{"Ann"});
    EXPECT_FALSE(host->presence(guest->id())) << "the guest said nothing yet";

    ASSERT_TRUE(guest->set_presence({"Bob", true, false}));  // once there
    ASSERT_TRUE(wait_for([&] { return host.told("presence Bob muted"); }));
    EXPECT_EQ(host->presence(guest->id()), (Presence{"Bob", true, false}));
    EXPECT_EQ(host->set_presence({std::string(Presence::kMaxNameSize + 1, 'x')}).error(),
              Errc::InvalidArgument);
}

TEST_F(CallTest, EachSaysWhoseItIs) {
    const PersonKey ann = PersonKey::generate();
    const std::array<uint8_t, 16> secret = random_bytes<16>();
    Side host;
    CallConfig config = room();
    config.identity = [&](const PeerId& node) {
        return IdentityCard{.certificate = certify(ann, node), .request_secret = secret};
    };
    host.start(std::move(config), false, false);
    ASSERT_TRUE(host->set_presence({"Ann"}));
    Side guest;
    guest.start(room(RatsUrl{host.address()}), false, false);
    ASSERT_TRUE(wait_for([&] { return guest.told("presence Ann"); }));
    const std::optional<IdentityCard> card = guest->identity(host->id());
    ASSERT_TRUE(card);
    EXPECT_EQ(card->certificate.person, ann.id());
    EXPECT_EQ(card->certificate.device, host->id());
    EXPECT_EQ(card->request_secret, secret);
    EXPECT_EQ(guest->presence(host->id())->name, "Ann") << "the name beside it";
    // Muted, and still whose it is.
    ASSERT_TRUE(host->set_presence({"Ann", true, false}));
    ASSERT_TRUE(wait_for([&] { return guest.told("presence Ann muted"); }));
    EXPECT_TRUE(guest->identity(host->id()));
    EXPECT_FALSE(host->identity(guest->id())) << "the guest is nobody's";
}

TEST_F(CallTest, ASideThatPlaysPicturesSaysWhatItDecodes) {
    Side host;
    host.start(room(), false, false);
    Side guest;
    CallConfig config = room(RatsUrl{host.address()});
    config.playback.decodes = std::vector{Codec::H264};  // a phone's, of an older kind
    guest.start(std::move(config));
    ASSERT_TRUE(wait_for([&] {
        const std::optional<Presence> said = host->presence(guest->id());
        return said && said->decodes == std::vector{Codec::H264};
    }));
    // And keeps saying it under a name.
    ASSERT_TRUE(guest->set_presence({"Bob"}));
    ASSERT_TRUE(wait_for([&] {
        const std::optional<Presence> said = host->presence(guest->id());
        return said && said->name == "Bob";
    }));
    EXPECT_EQ(host->presence(guest->id())->decodes, std::vector{Codec::H264});
}

TEST_F(CallTest, InARoomEveryoneMeetsEveryoneWhoeverTheyJoinThrough) {
    Side host;
    host.start(room(), /*pictures=*/false, /*camera=*/false);
    // Two join through the host at once, a third through one of them.
    Side ann;
    Side bob;
    ann.start(room(RatsUrl{host.address()}), false, false);
    bob.start(room(RatsUrl{host.address()}), false, false);
    Side carl;
    carl.start(room(RatsUrl{ann.address()}), false, false);
    const std::vector<Side*> members{&host, &ann, &bob, &carl};
    for (Side* member : members) member->publish_voice();
    const auto all_met = [&] {
        return std::ranges::all_of(members, [&](Side* member) {
            return (*member)->peers().size() == members.size() - 1 &&
                   (*member)->voice_stats().size() == members.size() - 1;
        });
    };
    const auto state = [&] {
        std::string text;
        for (Side* member : members) {
            text += std::to_string((*member)->peers().size()) + " peers, " +
                    std::to_string((*member)->voice_stats().size()) + " voices; " +
                    ::testing::PrintToString(member->events()) + "\n";
        }
        return text;
    };
    ASSERT_TRUE(wait_for(all_met)) << state();

    // One leaves, and comes back through another: everyone meets again.
    bob.hang_up();
    ASSERT_TRUE(wait_for([&] {
        return host->peers().size() == 2 && ann->peers().size() == 2 && carl->peers().size() == 2 &&
               host->voice_stats().size() == 2;
    }));
    bob.start(room(RatsUrl{carl.address()}), false, false);
    bob.publish_voice();
    EXPECT_TRUE(wait_for(all_met));
}

TEST_F(CallTest, TwoMembersWithNoWayBetweenThemMeetThroughAThird) {
    // Bob's network lets only UDP through and Carl's only TCP: no link of
    // theirs can ever join them, and no server is there to carry them. Ann
    // reaches both, and carries them — Carl's leg a TCP one, as a member's
    // whose network blocks the other way.
    Side ann;
    ann.start(room(), false, false);
    CallConfig udp_only = room(RatsUrl{ann.address()});
    udp_only.tcp = false;
    Side bob;
    bob.start(std::move(udp_only), false, false);
    CallConfig tcp_only = room(RatsUrl{ann.address()});
    tcp_only.udp = false;
    Side carl;
    carl.start(std::move(tcp_only), false, false);
    const std::vector<Side*> members{&ann, &bob, &carl};
    for (Side* member : members) member->publish_voice();

    const auto state = [&] {
        std::string text;
        for (Side* member : members) {
            text += std::to_string((*member)->peers().size()) + " peers, " +
                    std::to_string((*member)->voice_stats().size()) + " voices; " +
                    ::testing::PrintToString(member->events()) + "\n";
        }
        return text;
    };
    ASSERT_TRUE(wait_for(
        [&] {
            return std::ranges::all_of(members, [&](Side* member) {
                return (*member)->peers().size() == 2 && (*member)->voice_stats().size() == 2;
            });
        },
        30s))
        << state();
    EXPECT_TRUE(bob->relayed(carl->id()));
    EXPECT_TRUE(carl->relayed(bob->id()));
    EXPECT_FALSE(bob->relayed(ann->id()));
    EXPECT_FALSE(carl->relayed(ann->id()));

    // And they hear each other through her, both ways.
    const size_t from_carl = bob.heard_from(carl->id());
    const size_t from_bob = carl.heard_from(bob->id());
    EXPECT_TRUE(wait_for([&] {
        return bob.heard_from(carl->id()) >= from_carl + 25 &&
               carl.heard_from(bob->id()) >= from_bob + 25;
    })) << state();
}

/// What a ratcast-server is to a call: a node it meets the others at, which
/// carries what no punch gets through.
class StandInServer {
public:
    explicit StandInServer(bool forward = false) : node_(node_config()) {
        if (forward)
            node_.add_subsystem(std::make_unique<MediaService>(SessionHandlers{},
                                                               SessionConfig{.forwarder = true}));
        librats::Rendezvous::Config meeting;
        meeting.serve = true;
        node_.add_subsystem(std::make_unique<librats::Rendezvous>(meeting));
        node_.add_subsystem(std::make_unique<librats::HolePunch>());
        librats::Relay::Config relay;
        relay.serve = true;
        node_.add_subsystem(std::make_unique<librats::Relay>(relay));
        EXPECT_TRUE(node_.start());
    }
    ~StandInServer() { node_.stop(); }

    /// Know `other`: each says Hello, a server the other's calls are told of.
    void meet(const StandInServer& other) {
        node_.connect("127.0.0.1", other.node_.listen_port());
        EXPECT_TRUE(wait_for([&] { return node_.peer(other.id()).has_value(); }));
    }

    const PeerId& id() const { return node_.local_id(); }
    librats::HostEndpoint address() const { return {"127.0.0.1", node_.listen_port()}; }

private:
    static librats::NodeConfig node_config() {
        librats::NodeConfig node;
        node.bind_address = "127.0.0.1";
        node.protocol = config().protocol;
        return node;
    }

    librats::Node node_;
};

/// A call met by peer id at `server`, and there alone.
CallConfig at_server(const StandInServer& server, std::optional<RatsUrl> dial = std::nullopt) {
    CallConfig config = ratcast::test::config(std::move(dial));
    config.discoverable = !config.dial;
    config.dht = false;
    config.servers = {server.address()};
    return config;
}

/// A room's member whose links go lost after `lost_after` of silence, and
/// whose lost peers are dialed again for `redial_for`.
CallConfig quick_to_lose(std::optional<RatsUrl> dial = std::nullopt,
                         Duration lost_after = std::chrono::seconds(4),
                         Duration redial_for = std::chrono::seconds(30)) {
    CallConfig config = room(std::move(dial));
    config.lost_after = lost_after;
    config.redial_for = redial_for;
    return config;
}

/// Ann and Bob in one room, each knowing the other's name.
void meet(Side& ann, Side& bob) {
    ASSERT_TRUE(ann->set_presence({.name = "Ann"}));
    ASSERT_TRUE(bob->set_presence({.name = "Bob"}));
    ASSERT_TRUE(wait_for([&] {
        const std::optional<Presence> bob_said = ann->presence(bob->id());
        return ann->peers().size() == 1 && bob_said && bob_said->name == "Bob";
    }));
}

TEST_F(CallTest, AMemberWhoseNetworkGoesIsAwayAndComesBackByItself) {
    Side ann;
    ann.start(quick_to_lose(), false, false);
    test::UdpPath path(ann->port());
    Side bob;
    bob.start(quick_to_lose(RatsUrl{librats::HostEndpoint{"127.0.0.1", path.port()}}), false,
              false);
    meet(ann, bob);
    ann.publish_voice();  // something Bob answers, even silent
    EXPECT_FALSE(ann->interrupted(bob->id()));

    // Gone quiet: cut off, not yet lost.
    path.dead = true;
    EXPECT_TRUE(wait_for([&] { return ann->interrupted(bob->id(), std::chrono::seconds(1)); },
                         std::chrono::seconds(3)));
    EXPECT_EQ(ann->peers().size(), 1u) << "kept while it may come back";

    // Lost: away, still known by name, dialed again where it said it listens
    // — here, past the dead path — and back.
    ASSERT_TRUE(wait_for([&] { return ann.told("lost"); }));
    EXPECT_TRUE(wait_for([&] { return ann.told_times("joined") == 2; }))
        << ::testing::PrintToString(ann.events());
    EXPECT_TRUE(ann->away().empty());
    EXPECT_FALSE(ann->interrupted(bob->id()));
    EXPECT_FALSE(ann.told("left")) << "never gone";
    ASSERT_TRUE(ann->presence(bob->id())) << "known by name throughout";
    EXPECT_EQ(ann->presence(bob->id())->name, "Bob");
}

TEST_F(CallTest, AMemberLostWhileAwayIsShownAwayByNameAndLeftInTime) {
    Side ann;
    ann.start(quick_to_lose(std::nullopt, std::chrono::milliseconds(1500), std::chrono::seconds(2)),
              false, false);
    test::UdpPath path(ann->port());
    Side bob;
    bob.start(quick_to_lose(RatsUrl{librats::HostEndpoint{"127.0.0.1", path.port()}}), false,
              false);
    meet(ann, bob);
    const PeerId bob_id = bob->id();

    // Gone with the network down: the goodbye never comes.
    path.dead = true;
    bob.hang_up();
    ASSERT_TRUE(wait_for([&] { return ann.told("lost"); }));
    EXPECT_EQ(ann->away(), std::vector{bob_id});
    EXPECT_TRUE(ann->peers().empty());
    EXPECT_TRUE(ann->interrupted(bob_id));
    ASSERT_TRUE(ann->presence(bob_id));
    EXPECT_EQ(ann->presence(bob_id)->name, "Bob") << "known by name while away";

    EXPECT_TRUE(wait_for([&] { return ann.told("left"); })) << "given up on in time";
    EXPECT_TRUE(ann->away().empty());
    EXPECT_FALSE(ann->presence(bob_id));
}

TEST_F(CallTest, AMemberWhoHangsUpIsLeftAtOnce) {
    Side ann;
    ann.start(quick_to_lose(), false, false);
    Side bob;
    bob.start(quick_to_lose(RatsUrl{ann.address()}), false, false);
    ASSERT_TRUE(wait_for([&] { return ann->peers().size() == 1; }));
    bob.hang_up();
    EXPECT_TRUE(wait_for([&] { return ann.told("left"); }, std::chrono::seconds(2)));
    EXPECT_FALSE(ann.told("lost")) << "a goodbye is no loss";
    EXPECT_TRUE(ann->away().empty());
}

TEST_F(CallTest, WhatIsSaidReachesEveryMemberAndOneWhoComesLaterReadsIt) {
    Side host;
    host.start(room(), false, false);
    Side ann;
    ann.start(room(RatsUrl{host.address()}), false, false);
    meet(host, ann);  // named Ann and Bob
    ASSERT_TRUE(host->set_presence({.name = "Host"}));
    ASSERT_TRUE(ann->set_presence({.name = "Ann"}));

    const Result<ChatMessage> hi = ann->say("hi, all");
    ASSERT_TRUE(hi);
    EXPECT_EQ(hi->name, "Ann");
    EXPECT_EQ(hi->author, ann->id());
    ASSERT_TRUE(wait_for([&] { return host.told("said Ann: hi, all"); }));
    ASSERT_TRUE(host->say("welcome"));
    ASSERT_TRUE(wait_for([&] { return ann.told("said Host: welcome"); }));

    // Bob comes later, through Ann, and reads it all — once.
    Side bob;
    bob.start(room(RatsUrl{ann.address()}), false, false);
    ASSERT_TRUE(wait_for([&] { return bob->peers().size() == 2; }));
    ASSERT_TRUE(wait_for([&] { return bob->chat().size() == 2; }));
    EXPECT_EQ(bob->chat(), host->chat());
    EXPECT_EQ(bob->chat(), ann->chat());
    ASSERT_TRUE(bob->set_presence({.name = "Bob"}));
    ASSERT_TRUE(bob->say("sorry I'm late"));
    for (Side* other : {&host, &ann}) {
        EXPECT_TRUE(wait_for([&] { return other->told("said Bob: sorry I'm late"); }));
    }
    std::this_thread::sleep_for(200ms);
    EXPECT_EQ(bob.told_times("said Ann: hi, all"), 1u);
    EXPECT_EQ(host->say("").error(), Errc::InvalidArgument);
}

namespace {

/// A folder of the test's own, gone after it.
class Folder {
public:
    explicit Folder(const std::string& name)
        : path_(std::filesystem::temp_directory_path() /
                ("ratcast-" + name + "-" + std::to_string(std::random_device{}()))) {
        std::filesystem::create_directories(path_);
    }
    ~Folder() {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    const std::filesystem::path& path() const { return path_; }
    std::string utf8(const std::filesystem::path& inside = {}) const {
        const std::u8string text = (inside.empty() ? path_ : path_ / inside).u8string();
        return {reinterpret_cast<const char*>(text.data()), text.size()};
    }

private:
    std::filesystem::path path_;
};

std::vector<char> read_all(const std::string& utf8) {
    std::ifstream in(std::filesystem::path(std::u8string(utf8.begin(), utf8.end())),
                     std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

}  // namespace

TEST_F(CallTest, AFileSaidIsFetchedOfWhoeverHasIt) {
    Folder ann_files("ann");
    Folder bob_files("bob");
    Folder cat_files("cat");
    // Of a few megabytes, written where Ann has it.
    std::vector<char> bytes(3 * 1024 * 1024 + 17);
    std::mt19937 random(7);
    for (char& byte : bytes) byte = static_cast<char>(random());
    const std::string original = ann_files.utf8("holiday.bin");
    std::ofstream(ann_files.path() / "holiday.bin", std::ios::binary)
        .write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    const Result<FileId> id = file_id(original);
    ASSERT_TRUE(id);
    EXPECT_EQ(*id,
              file_id(std::span(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size())));
    const ChatAttachment attachment{.id = *id, .name = "отпуск 1.bin", .size = bytes.size()};

    Side ann;
    CallConfig ann_config = room();
    ann_config.files_dir = ann_files.utf8("fetched");
    ann.start(ann_config, false, false);
    Side bob;
    CallConfig bob_config = room(RatsUrl{ann.address()});
    bob_config.files_dir = bob_files.utf8();
    bob.start(bob_config, false, false);
    meet(ann, bob);

    ASSERT_TRUE(ann->say("look", {SharedFile{attachment, original}}));
    ASSERT_TRUE(wait_for([&] { return bob.told("said Ann: look"); }));
    ASSERT_EQ(bob->chat().back().attachments, std::vector{attachment});
    EXPECT_EQ(ann->file(*id), original);

    // Bob asks Ann for it, and has it: under its name, in a folder of its id.
    ASSERT_TRUE(bob->fetch_file(attachment, ann->id()));
    ASSERT_TRUE(wait_for([&] { return bob.fetched(*id).has_value(); }, 20s));
    const Result<std::string> at = *bob.fetched(*id);
    ASSERT_TRUE(at) << to_string(at.error());
    EXPECT_EQ(*at, bob_files.utf8(std::filesystem::path(to_hex(*id)) / u8"отпуск 1.bin"));
    EXPECT_EQ(read_all(*at), bytes);
    EXPECT_EQ(bob->file(*id), *at);

    // Ann goes. Cat comes later, through Bob, asks Ann first as she said it —
    // she is not there — and has it of Bob.
    const PeerId ann_id = ann->id();
    ann.hang_up();
    ASSERT_TRUE(wait_for([&] { return bob->peers().empty(); }));
    Side cat;
    CallConfig cat_config = room(RatsUrl{bob.address()});
    cat_config.files_dir = cat_files.utf8();
    cat.start(cat_config, false, false);
    ASSERT_TRUE(wait_for([&] { return cat->chat().size() == 1; }));
    ASSERT_TRUE(cat->fetch_file(cat->chat().back().attachments[0], ann_id));
    ASSERT_TRUE(wait_for([&] { return cat.fetched(*id).has_value(); }, 20s));
    ASSERT_TRUE(*cat.fetched(*id));
    EXPECT_EQ(read_all(**cat.fetched(*id)), bytes);

    // One nobody has is not to be had.
    ChatAttachment unknown = attachment;
    unknown.id.fill(3);
    ASSERT_TRUE(cat->fetch_file(unknown, bob->id()));
    ASSERT_TRUE(wait_for([&] { return cat.fetched(unknown.id).has_value(); }));
    EXPECT_EQ(cat.fetched(unknown.id)->error(), Errc::Unavailable);
}

TEST_F(CallTest, AFileFetchedCanBeStopped) {
    Folder ann_files("ann");
    Folder bob_files("bob");
    // Large enough to be under way when it is stopped.
    std::vector<char> bytes(192 * 1024 * 1024, 'x');
    const std::string original = ann_files.utf8("big.bin");
    std::ofstream(ann_files.path() / "big.bin", std::ios::binary)
        .write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    const ChatAttachment attachment{
        .id = *file_id(original), .name = "big.bin", .size = bytes.size()};

    Side ann;
    CallConfig ann_config = room();
    ann_config.files_dir = ann_files.utf8("fetched");
    ann.start(ann_config, false, false);
    Side bob;
    CallConfig bob_config = room(RatsUrl{ann.address()});
    bob_config.files_dir = bob_files.utf8();
    bob.start(bob_config, false, false);
    meet(ann, bob);
    ASSERT_TRUE(ann->say("", {SharedFile{attachment, original}}));

    ASSERT_TRUE(bob->fetch_file(attachment, ann->id()));
    ASSERT_TRUE(wait_for([&] { return bob.received(attachment.id) > 0; }, 20s));
    bob->stop_fetching(attachment.id);
    ASSERT_TRUE(wait_for([&] { return bob.fetched(attachment.id).has_value(); }));
    EXPECT_EQ(bob.fetched(attachment.id)->error(), Errc::Cancelled);
    EXPECT_FALSE(bob->file(attachment.id));
}

TEST_F(CallTest, WhatWasSaidWhileAMemberWasAwayIsToldItOnItsReturn) {
    Side ann;
    ann.start(quick_to_lose(std::nullopt, std::chrono::milliseconds(1500)), false, false);
    test::UdpPath path(ann->port());
    Side bob;
    bob.start(quick_to_lose(RatsUrl{librats::HostEndpoint{"127.0.0.1", path.port()}},
                            std::chrono::milliseconds(1500)),
              false, false);
    meet(ann, bob);

    path.dead = true;
    ASSERT_TRUE(wait_for([&] { return ann.told("lost"); }));
    ASSERT_TRUE(ann->say("are you there?"));
    path.dead = false;
    ASSERT_TRUE(wait_for([&] { return bob.told("said Ann: are you there?"); }))
        << ::testing::PrintToString(bob.events());
    EXPECT_EQ(bob->chat(), ann->chat());
}

TEST_F(CallTest, CallsMeetByPeerIdAtAServerWhichIsNoMember) {
    StandInServer server;
    Side host;
    host.start(at_server(server), /*pictures=*/false, /*camera=*/false);
    host.publish_voice();
    Side guest;
    guest.start(at_server(server, RatsUrl{host->id()}), false, false);

    ASSERT_TRUE(wait_for([&] { return guest.heard_from(host->id()) > 0; }))
        << ::testing::PrintToString(guest.events());
    EXPECT_EQ(host->peers(), std::vector<PeerId>{guest->id()});
    EXPECT_EQ(guest->peers(), std::vector<PeerId>{host->id()});
    EXPECT_EQ(guest.told_times("joined"), 1u) << "the server was taken for a member";
    EXPECT_EQ(host.told_times("joined"), 1u);
    EXPECT_FALSE(guest.told("left"));
    EXPECT_EQ(host->servers(), std::vector<PeerId>{server.id()});
}

TEST_F(CallTest, RevokingAManagedViewerKeepsTheOtherViewerPlaying) {
    VideoEncoderConfig probe;
    probe.width = 320;
    probe.height = 240;
    if (!open_video_encoder(probe)) GTEST_SKIP() << "no video encoder here";

    StandInServer server(true);
    const RoomSecret secret{};
    CallConfig managed = at_server(server, RatsUrl{secret});
    managed.mesh = true;
    managed.managed_room = true;
    CallConfig hosting = managed;
    hosting.screen_via_server = true;
    Side host, removed, stays;
    host.start(hosting, false, false);
    removed.start(managed);
    stays.start(managed);
    ASSERT_TRUE(wait_for([&] { return !host->servers().empty(); }));
    EXPECT_TRUE(host->peers().empty());
    ScreenShareConfig share{.window = true};
    share.video.bitrate = 1'000'000;
    ASSERT_TRUE(publish_screen_share(*host,
                                     {.pictures = std::make_unique<PatternSource>(
                                          PatternConfig{PixelFormat::NV12, 320, 240, 30, 1})},
                                     share));

    host->set_room_members({removed->id(), stays->id()});
    removed->set_room_members({host->id(), stays->id()});
    stays->set_room_members({host->id(), removed->id()});
    host->set_room_members({removed->id(), stays->id()});
    ASSERT_TRUE(wait_for([&] { return removed.pictures() >= 5 && stays.pictures() >= 5; }));

    host->set_room_members({stays->id()});
    stays->set_room_members({host->id()});
    EXPECT_EQ(host->peers(), std::vector<PeerId>{stays->id()});
    std::this_thread::sleep_for(2s);  // Drain pictures sealed with the previous media key.
    const size_t cut = removed.pictures();
    const size_t playing = stays.pictures();
    ASSERT_TRUE(wait_for([&] { return stays.pictures() >= playing + 15; }));
    EXPECT_EQ(removed.pictures(), cut);
}

// A room's member that knows no server meets at the one another member names:
// the server, met as a member for a moment, is said to have left.
TEST_F(CallTest, AServerAMemberNamesIsNoMemberEither) {
    StandInServer server;
    Side host;
    CallConfig hosting = room();
    hosting.discoverable = true;
    hosting.dht = false;
    hosting.servers = {server.address()};
    host.start(hosting, false, false);
    // Met before the guest asks the host whom it knows: asked once, as it
    // connects, the host names only the peers it has then.
    ASSERT_TRUE(wait_for([&] { return host->servers() == std::vector<PeerId>{server.id()}; }));
    EXPECT_TRUE(host->peers().empty());
    EXPECT_FALSE(host.told("joined"));
    Side guest;
    CallConfig joining = room(RatsUrl{host.address()});
    guest.start(joining, false, false);

    ASSERT_TRUE(wait_for([&] { return guest->peers() == std::vector<PeerId>{host->id()}; }));
    // The host's peer exchange named the server; met, it said Hello.
    ASSERT_TRUE(wait_for([&] { return guest->servers() == std::vector<PeerId>{server.id()}; }));
    EXPECT_EQ(guest->peers(), std::vector<PeerId>{host->id()});
    EXPECT_TRUE(wait_for([&] { return guest.told_times("left") == 1; }));
    EXPECT_EQ(guest.told_times("joined"), 2u);
}

// The server a call meets at tells it of the others it knows; the call keeps
// them in its data directory, and the next one there knows them from the start.
TEST_F(CallTest, ACallKeepsTheServersItIsToldOfForTheNext) {
    StandInServer server, other;
    server.meet(other);
    const std::filesystem::path folder =
        std::filesystem::temp_directory_path() / "ratcast_call_known_servers";
    std::filesystem::remove_all(folder);
    const auto knows = [](Side& side, const librats::HostEndpoint& at) {
        const std::vector<librats::HostEndpoint> known = side->known_servers();
        return std::ranges::find(known, at) != known.end();
    };
    const auto knows_other = [&](Side& side) { return knows(side, other.address()); };

    Side first;
    CallConfig config = at_server(server);
    config.data_dir = folder.string();
    first.start(config, false, false);
    EXPECT_TRUE(wait_for([&] { return knows_other(first); }));
    EXPECT_FALSE(knows(first, server.address())) << "told of the server it is at";
    first.hang_up();

    Side next;
    CallConfig alone = config;
    alone.servers = {};
    next.start(alone, false, false);
    EXPECT_TRUE(knows_other(next));
    next.hang_up();
    std::filesystem::remove_all(folder);
}

// Two that named no server meet at one of those they know, chosen alike by
// the call's key though their lists differ. On loopback every server is one
// host, whose first given is the one chosen.
TEST_F(CallTest, CallsMeetAtAServerTheyChoseOfThoseTheyKnow) {
    StandInServer only_host, both, only_guest;
    const auto knowing = [](CallConfig config, std::vector<librats::HostEndpoint> servers) {
        config.dht = false;
        config.chosen_servers = 2;
        config.built_in_servers = std::move(servers);
        return config;
    };
    Side host;
    CallConfig hosting = config();
    hosting.discoverable = true;
    host.start(knowing(hosting, {both.address(), only_host.address()}), false, false);
    host.publish_voice();
    Side guest;
    guest.start(knowing(config(RatsUrl{host->id()}), {both.address(), only_guest.address()}), false,
                false);

    ASSERT_TRUE(wait_for([&] { return guest.heard_from(host->id()) > 0; }))
        << ::testing::PrintToString(guest.events());
    EXPECT_EQ(host->servers(), std::vector<PeerId>{both.id()});
    EXPECT_EQ(guest->servers(), std::vector<PeerId>{both.id()});
    EXPECT_EQ(guest->peers(), std::vector<PeerId>{host->id()});
}

// A room by its secret is nobody's: its members meet under its key, whoever
// comes first — the one that made it too — and a call of another secret meets
// none of them.
TEST_F(CallTest, ARoomByItsSecretIsMetByWhoeverComes) {
    StandInServer server;
    const auto member = [&](const RoomSecret& secret) {
        CallConfig config = room(RatsUrl{secret});
        config.dht = false;
        config.servers = {server.address()};
        return config;
    };
    const RoomSecret ours = RoomSecret::random();
    Side ann, bob, carl, eve;
    ann.start(member(ours), false, false);
    bob.start(member(ours), false, false);
    carl.start(member(ours), false, false);
    eve.start(member(RoomSecret::random()), false, false);

    const auto with_two = [](Side& side) { return side->peers().size() == 2; };
    ASSERT_TRUE(wait_for([&] { return with_two(ann) && with_two(bob) && with_two(carl); }));
    EXPECT_TRUE(eve->peers().empty());
    // Its first invite the room's secret, with the server it is met at.
    const std::vector<std::string> invites = ann->invites();
    ASSERT_FALSE(invites.empty());
    EXPECT_EQ(parse_rats_link(invites.front()), (RatsLink{ours, {server.address()}}));
    for (const std::string& invite : invites)
        EXPECT_FALSE(std::holds_alternative<PeerId>(parse_rats_link(invite)->url)) << invite;
}

// A room's link names the servers its members meet at, which whoever joins by
// it meets at too, and names in its own.
TEST_F(CallTest, AnInviteNamesTheServersTheRoomIsMetAt) {
    StandInServer server;
    Side host;
    CallConfig hosting = room();
    hosting.discoverable = true;
    hosting.dht = false;
    hosting.servers = {server.address()};
    host.start(hosting, false, false);
    const std::vector<std::string> invites = host->invites();
    ASSERT_FALSE(invites.empty());
    const std::optional<RatsLink> link = parse_rats_link(invites.front());
    ASSERT_TRUE(link);
    EXPECT_EQ(link->url, RatsUrl{host->id()});
    EXPECT_EQ(link->via, std::vector{server.address()});

    Side guest;
    CallConfig joining = room(link->url);
    joining.dht = false;
    joining.servers = link->via;
    guest.start(joining, false, false);
    ASSERT_TRUE(wait_for([&] { return guest->peers() == std::vector<PeerId>{host->id()}; }));
    EXPECT_EQ(guest->invites().front(), invites.front());
}

TEST(CallInvites, NameTheAddressAndPortItListensOn) {
    Result<std::unique_ptr<Call>> listening = Call::start(config());
    ASSERT_TRUE(listening);
    const uint16_t port = (*listening)->port();
    EXPECT_NE(port, 0u);
    EXPECT_EQ((*listening)->invites(),
              std::vector<std::string>{"rats://127.0.0.1:" + std::to_string(port)});

    CallConfig dialing = config();
    dialing.listen = false;
    Result<std::unique_ptr<Call>> dialer = Call::start(dialing);
    ASSERT_TRUE(dialer);
    EXPECT_EQ((*dialer)->port(), 0u);
    EXPECT_TRUE((*dialer)->invites().empty());
}

}  // namespace
