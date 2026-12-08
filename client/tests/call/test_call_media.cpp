// Sharing, recording, camera selection, volume and publication on loopback.
#include "call_fixture.h"

#include "ratcast/client/call_monitor.h"

#include <filesystem>
#include <future>

using namespace ratcast;
using namespace ratcast::test;
using namespace std::chrono_literals;

TEST_F(CallTest, AScreenShareGoesAsPicturesAndMusic) {
    VideoEncoderConfig probe;
    probe.width = 320;
    probe.height = 240;
    if (!open_video_encoder(probe)) GTEST_SKIP() << "no AV1 encoder here";

    Side host;
    host.start(config());
    ScreenShareConfig share{.window = true};
    share.video.bitrate = 1'000'000;
    ASSERT_TRUE(publish_screen_share(
        *host,
        {.pictures =
             std::make_unique<PatternSource>(PatternConfig{PixelFormat::NV12, 320, 240, 30, 1}),
         .sound = std::make_unique<ToneSource>(ToneConfig{.format = {48'000, 2}})},
        share));
    Side guest;
    guest.start(config(RatsUrl{host.address()}));
    ASSERT_TRUE(wait_for([&] { return guest.pictures() >= 10 && guest.heard() >= 10; }));
    EXPECT_TRUE(guest.told("playing window"));
    EXPECT_TRUE(guest.told("playing sound"));
    const std::optional<OutgoingStreamStats> pictures = host->session().outgoing_stats(1);
    ASSERT_TRUE(pictures);
    EXPECT_GT(pictures->bitrate, 0u) << "rate-controlled";
    EXPECT_LE(pictures->bitrate, 1'000'000u);
    ASSERT_TRUE(guest->sound_stats());
    EXPECT_EQ(guest->sound_stats()->jitter.lost, 0u);

    // Stopped, and the call goes on.
    unpublish_screen_share(*host);
    EXPECT_TRUE(wait_for([&] { return guest.told("ended window") && guest.told("ended sound"); }));
    EXPECT_FALSE(host->session().outgoing_stats(kScreenStream));
    EXPECT_FALSE(host->session().outgoing_stats(kScreenSoundStream));
    EXPECT_EQ(guest->peers().size(), 1u);
}

TEST_F(CallTest, ChangingShareCadenceKeepsViewersAndSound) {
    VideoEncoderConfig probe;
    probe.width = 320;
    probe.height = 240;
    if (!open_video_encoder(probe)) GTEST_SKIP() << "no AV1 encoder here";

    Side host;
    host.start(config());
    ScreenShareConfig share{.window = true};
    share.video.frame_rate_num = 60;
    share.video.bitrate = 1'000'000;
    share.bitrate_by_size = false;
    ASSERT_TRUE(publish_screen_share(
        *host,
        {.pictures =
             std::make_unique<PatternSource>(PatternConfig{PixelFormat::NV12, 320, 240, 60, 1}),
         .sound = std::make_unique<ToneSource>(ToneConfig{.format = {48'000, 2}})},
        share));
    Side guest;
    guest.start(config(RatsUrl{host.address()}));
    ASSERT_TRUE(wait_for([&] { return guest.pictures() >= 10 && guest.heard() >= 10; }));

    EXPECT_EQ(host->set_video_cadence(kScreenStream, {0, 1, 400'000, 0, 0}, {}).error(),
              Errc::InvalidArgument);
    EXPECT_EQ(host->set_video_cadence(kScreenSoundStream, {30, 1, 400'000, 0, 0}, {}).error(),
              Errc::InvalidArgument);

    for (auto [fps, cap] : {std::pair{30u, 400'000u}, std::pair{60u, 1'000'000u}}) {
        std::promise<Result<void>> complete;
        auto changed = complete.get_future();
        const size_t pictures = guest.pictures();
        const size_t heard = guest.heard();
        auto requested = host->set_video_cadence(
            kScreenStream, {fps, 1, cap, 0, 0},
            [complete = std::make_shared<std::promise<Result<void>>>(std::move(complete))](
                Result<void> outcome) { complete->set_value(outcome); });
        ASSERT_TRUE(requested);
        ASSERT_EQ(changed.wait_for(3s), std::future_status::ready);
        ASSERT_TRUE(changed.get());
        ASSERT_TRUE(wait_for([&] {
            for (const auto& stream : guest->session().offered()) {
                if (stream.description.id != kScreenStream) continue;
                if (const auto* format = std::get_if<VideoFormat>(&stream.description.format))
                    return format->frame_rate_num == fps;
            }
            return false;
        }));
        ASSERT_TRUE(wait_for([&] { return guest.pictures() >= pictures + 12; }));
        ASSERT_TRUE(wait_for([&] { return guest.heard() >= heard + 10; }));
        const auto sent = host->session().outgoing_stats(kScreenStream);
        ASSERT_TRUE(sent);
        EXPECT_LE(sent->bitrate, cap);
        EXPECT_FALSE(guest.told("ended window"));
        EXPECT_FALSE(guest.told("ended sound"));
        EXPECT_EQ(guest.told_times("playing window"), 1u);
    }
}

TEST_F(CallTest, EachSideRecordsTheShareAsItHasIt) {
    VideoEncoderConfig probe;
    probe.width = 320;
    probe.height = 240;
    if (!open_video_encoder(probe)) GTEST_SKIP() << "no AV1 encoder here";
    const std::string base = (std::filesystem::temp_directory_path() /
                              ("ratcast-call-recording-" +
                               std::to_string(::testing::UnitTest::GetInstance()->random_seed())))
                                 .string();
    const std::vector<std::string> files = {base + "-host.mkv", base + "-guest.mkv",
                                            base + "-guest.opus"};
    struct Remove {
        const std::vector<std::string>& files;
        ~Remove() {
            for (const std::string& file : files) {
                std::error_code ignored;
                std::filesystem::remove(file, ignored);
            }
        }
    } remove{files};

    // The host shares pictures with music; the guest watches, and talks.
    Side host;
    host.start(config());
    ScreenShareConfig share{.window = true};
    share.video.bitrate = 1'000'000;
    ASSERT_TRUE(publish_screen_share(
        *host,
        {.pictures =
             std::make_unique<PatternSource>(PatternConfig{PixelFormat::NV12, 320, 240, 30, 1}),
         .sound = std::make_unique<ToneSource>(ToneConfig{.format = {48'000, 2}})},
        share));
    Side guest;
    guest.start(config(RatsUrl{host.address()}));
    guest.publish_voice();
    ASSERT_TRUE(wait_for([&] { return guest.pictures() >= 10 && guest.heard() >= 10; }));

    // The host records what it sends, the guest what it plays and says.
    ASSERT_TRUE(host->record({.kind = RecordingKind::Video, .path = files[0]}));
    ASSERT_TRUE(guest->record({.kind = RecordingKind::Video, .path = files[1]}));
    EXPECT_EQ(guest->record({.kind = RecordingKind::Sound, .path = files[2]}).error(),
              Errc::InvalidArgument)
        << "one recording at a time";
    ASSERT_TRUE(wait_for([&] {
        const std::optional<RecorderStats> at_host = host->recording();
        const std::optional<RecorderStats> at_guest = guest->recording();
        return at_host && at_host->pictures >= 30 && at_guest && at_guest->pictures >= 30;
    }));
    for (Side* side : {&host, &guest}) {
        const std::optional<RecorderStats> stats = (*side)->recording();
        ASSERT_TRUE(stats);
        EXPECT_EQ(stats->parts, 1u);
        EXPECT_FALSE(stats->failed);
        EXPECT_TRUE((*side)->stop_recording());
        EXPECT_FALSE((*side)->recording());
    }
    EXPECT_GT(std::filesystem::file_size(files[0]), 10'000u);
    EXPECT_GT(std::filesystem::file_size(files[1]), 10'000u);

    // The sound alone: its file there at once.
    ASSERT_TRUE(guest->record({.kind = RecordingKind::Sound, .path = files[2]}));
    std::this_thread::sleep_for(1500ms);
    ASSERT_TRUE(guest->stop_recording());
    EXPECT_GT(std::filesystem::file_size(files[2]), 5'000u);
}

TEST_F(CallTest, AScreenShareShowsAnotherWindowAndGoesOn) {
    VideoEncoderConfig probe;
    probe.width = 320;
    probe.height = 240;
    if (!open_video_encoder(probe)) GTEST_SKIP() << "no AV1 encoder here";

    Side host;
    host.start(config());
    ScreenShareConfig share{.window = true};
    share.video.bitrate = 1'000'000;
    ASSERT_TRUE(publish_screen_share(
        *host,
        {.pictures =
             std::make_unique<PatternSource>(PatternConfig{PixelFormat::NV12, 320, 240, 30, 1}),
         .sound = std::make_unique<ToneSource>(ToneConfig{.format = {48'000, 2}})},
        share));
    Side guest;
    guest.start(config(RatsUrl{host.address()}));
    ASSERT_TRUE(wait_for([&] { return guest.pictures() >= 10 && guest.heard() >= 10; }));

    // Another window, larger: the guest goes on watching, the sound on playing.
    ASSERT_TRUE(
        switch_screen_share(*host, {.pictures = std::make_unique<PatternSource>(
                                        PatternConfig{PixelFormat::NV12, 480, 270, 30, 1})}));
    EXPECT_TRUE(wait_for(
        [&] { return guest->video_stats() && guest->video_stats()->player.width == 480u; }));
    const size_t pictures = guest.pictures();
    const size_t heard = guest.heard();
    EXPECT_TRUE(wait_for([&] { return guest.pictures() >= pictures + 10; }));
    EXPECT_TRUE(wait_for([&] { return guest.heard() >= heard + 10; }));
    EXPECT_FALSE(guest.told("ended window"));
    EXPECT_FALSE(guest.told("ended sound"));
    EXPECT_EQ(guest.told_times("playing window"), 1u);
    EXPECT_EQ(guest->video_stats()->player.decode_errors, 0u);

    // Nothing but a video stream published switches.
    EXPECT_EQ(
        host->switch_source(kScreenSoundStream, std::make_unique<PatternSource>(PatternConfig{}))
            .error(),
        Errc::InvalidArgument);
    EXPECT_EQ(host->switch_source(99, std::make_unique<PatternSource>(PatternConfig{})).error(),
              Errc::InvalidArgument);
    EXPECT_EQ(host->switch_source(kScreenStream, nullptr).error(), Errc::InvalidArgument);
    unpublish_screen_share(*host);
    EXPECT_EQ(
        switch_screen_share(*host, {.pictures = std::make_unique<PatternSource>(PatternConfig{})})
            .error(),
        Errc::InvalidArgument)
        << "nothing shared";
}

TEST_F(CallTest, ACameraPlaysApartFromTheScreen) {
    VideoEncoderConfig probe;
    probe.width = 320;
    probe.height = 240;
    if (!open_video_encoder(probe)) GTEST_SKIP() << "no AV1 encoder here";

    Side host;
    host.start(config());
    host.publish_pattern();
    std::atomic<size_t> previewed{0};
    ASSERT_TRUE(publish_camera(*host, with_preview(std::make_unique<PatternSource>(PatternConfig{
                                                       PixelFormat::NV12, 160, 120, 30, 1}),
                                                   [&](const VideoFrame&) { ++previewed; })));
    Side guest;
    guest.start(config(RatsUrl{host.address()}));
    ASSERT_TRUE(wait_for([&] { return guest.pictures() >= 10 && guest.camera_pictures() >= 10; }))
        << guest.pictures() << " pictures, " << guest.camera_pictures() << " of the camera";
    EXPECT_TRUE(guest.told("playing pattern"));
    EXPECT_TRUE(guest.told("playing camera"));
    ASSERT_TRUE(guest->video_stats());
    ASSERT_EQ(guest->camera_stats().size(), 1u);
    EXPECT_EQ(guest->video_stats()->player.width, 320u);
    EXPECT_EQ(guest->camera_stats().at(host->id()).player.width, 160u);
    EXPECT_GT(previewed.load(), 0u) << "the sender sees its camera";
    const std::optional<OutgoingStreamStats> camera = host->session().outgoing_stats(3);
    ASSERT_TRUE(camera);
    EXPECT_LE(camera->bitrate, 1'000'000u);

    // The camera off, the screen goes on.
    host->unpublish(3);
    ASSERT_TRUE(wait_for([&] { return guest.told("ended camera"); }));
    EXPECT_TRUE(guest->camera_stats().empty());
    const size_t before = guest.pictures();
    EXPECT_TRUE(wait_for([&] { return guest.pictures() >= before + 10; }));
}

TEST_F(CallTest, ACameraNobodyShowsIsNotReceived) {
    VideoEncoderConfig probe;
    probe.width = 160;
    probe.height = 120;
    if (!open_video_encoder(probe)) GTEST_SKIP() << "no AV1 encoder here";

    Side host;
    host.start(config());
    ASSERT_TRUE(publish_camera(
        *host, std::make_unique<PatternSource>(PatternConfig{PixelFormat::NV12, 160, 120, 30, 1})));
    host.publish_tone();
    Side guest;
    guest.start(config(RatsUrl{host.address()}), /*pictures=*/true, /*camera=*/false);
    ASSERT_TRUE(wait_for([&] { return guest.told("playing tone"); }));
    // Announced once its first picture is coded.
    ASSERT_TRUE(wait_for([&] { return host->session().outgoing_stats(3).has_value(); }));
    std::this_thread::sleep_for(200ms);  // as long as an answer would take on loopback
    EXPECT_FALSE(guest.told("playing camera")) << "not as the pictures either";
    EXPECT_EQ(host->session().outgoing_stats(3)->subscribers, 0u);
}

// ── Three in a call ─────────────────────────────────────────────────────────

TEST_F(CallTest, EveryonesVoiceAndCameraPlay) {
    VideoEncoderConfig probe;
    probe.width = 160;
    probe.height = 120;
    if (!open_video_encoder(probe)) GTEST_SKIP() << "no AV1 encoder here";

    Side host;
    host.start(config());
    Side ann;
    ann.start(config(RatsUrl{host.address()}));
    ann.publish_voice_and_camera();
    Side bob;
    bob.start(config(RatsUrl{host.address()}));
    bob.publish_voice_and_camera();

    // The host hears both and sees both, each apart.
    ASSERT_TRUE(wait_for([&] {
        return host->voice_stats().size() == 2 && host->camera_stats().size() == 2 &&
               host.camera_pictures() >= 20;
    })) << ::testing::PrintToString(host.events());
    EXPECT_EQ(host.told_times("playing voice"), 2u);
    EXPECT_EQ(host.told_times("playing camera"), 2u);
    std::vector<PeerId> asked = host.cameras_asked();
    std::sort(asked.begin(), asked.end());
    std::vector<PeerId> both{ann->id(), bob->id()};
    std::sort(both.begin(), both.end());
    EXPECT_EQ(asked, both) << "each camera to a place of its own";
    const size_t from_ann = host.heard_from(ann->id());
    const size_t from_bob = host.heard_from(bob->id());
    EXPECT_TRUE(wait_for([&] {
        return host.heard_from(ann->id()) >= from_ann + 25 &&
               host.heard_from(bob->id()) >= from_bob + 25;
    })) << "both mixed, playing, each told by whose";
    EXPECT_TRUE(wait_for([&] { return host->speaking().size() == 2; })) << "both heard speaking";
    const CallReport report = CallMonitor(*host).report();
    EXPECT_EQ(report.voices.size(), 2u);
    EXPECT_EQ(report.cameras.size(), 2u);

    // One leaves: the other is still heard and seen.
    bob.hang_up();
    ASSERT_TRUE(wait_for(
        [&] { return host->voice_stats().size() == 1 && host->camera_stats().size() == 1; }));
    EXPECT_TRUE(host->voice_stats().contains(ann->id()));
    EXPECT_TRUE(host->camera_stats().contains(ann->id()));
    EXPECT_EQ(host.told_times("ended voice"), 1u);
    EXPECT_EQ(host->speaking(), std::vector{ann->id()});
}

TEST_F(CallTest, OnlyTheCamerasOfTheLastToSpeakPlayWhenSoFewAre) {
    VideoEncoderConfig probe;
    probe.width = 160;
    probe.height = 120;
    if (!open_video_encoder(probe)) GTEST_SKIP() << "no AV1 encoder here";

    Side host;
    CallConfig one_camera = room();
    one_camera.playback.most_cameras = 1;
    host.start(one_camera, false);
    Side ann;
    ann.start(room(RatsUrl{host.address()}), false, false);
    Side bob;
    bob.start(room(RatsUrl{host.address()}), false, false);
    const auto camera = [](Side& side) {
        ASSERT_TRUE(publish_camera(*side, std::make_unique<PatternSource>(
                                              PatternConfig{PixelFormat::NV12, 160, 120, 30, 1})));
    };
    const auto receives = [&](Side& from) {
        const std::optional<IncomingStreamStats> stats =
            host->session().incoming_stats(from->id(), kCameraStream);
        return stats && stats->subscribed;
    };

    // Nobody spoke: the first offered plays, the other is not received.
    camera(ann);
    ASSERT_TRUE(wait_for([&] { return host->cameras() == std::vector{ann->id()}; }));
    camera(bob);
    ASSERT_TRUE(wait_for([&] { return host->session().offered().size() == 2; }));
    std::this_thread::sleep_for(500ms);
    EXPECT_EQ(host->cameras(), std::vector{ann->id()}) << "one that never spoke takes no place";
    EXPECT_FALSE(receives(bob));

    // Bob speaks: his camera in Ann's place.
    bob.publish_voice();
    ASSERT_TRUE(wait_for([&] { return host->cameras() == std::vector{bob->id()}; }));
    EXPECT_TRUE(receives(bob));
    // Ann's player is stopped — and unsubscribed — just after the choice,
    // outside the call's lock.
    EXPECT_TRUE(wait_for([&] { return !receives(ann); })) << "let go";
    EXPECT_TRUE(wait_for([&] {
        return host.told_times("ended camera") == 1 && host.told_times("playing camera") == 2;
    })) << ::testing::PrintToString(host.events());
    const size_t pictures = host.camera_pictures();
    EXPECT_TRUE(wait_for([&] { return host.camera_pictures() >= pictures + 10; }));

    // Ann speaks too, and Bob stops: Ann's again.
    ann.publish_voice();
    std::this_thread::sleep_for(500ms);
    EXPECT_EQ(host->cameras(), std::vector{bob->id()}) << "heard at once: kept";
    bob->unpublish(4);
    EXPECT_TRUE(wait_for([&] { return host->cameras() == std::vector{ann->id()}; }));
}

TEST_F(CallTest, EachVoicePlaysAsLoudAsThisSideSets) {
    Side host;
    host.start(config(), false, false);
    Side ann;
    ann.start(config(RatsUrl{host.address()}), false, false);
    ASSERT_TRUE(wait_for([&] { return host.told("joined"); }));

    // Set before the voice plays: it starts silent, yet heard speaking.
    host->set_volume(ann->id(), 0.0f);
    EXPECT_EQ(host->volume(ann->id()), 0.0f);
    ann.publish_voice();
    ASSERT_TRUE(wait_for([&] { return host.heard_from(ann->id()) >= 25; }));
    EXPECT_TRUE(wait_for([&] { return host->speaking() == std::vector{ann->id()}; }));
    EXPECT_EQ(host.loudest(), 0.0f);

    // Turned up and down as it plays; the tone is at half of full scale.
    host->set_volume(ann->id(), 1.0f);
    EXPECT_EQ(host->volume(ann->id()), 1.0f);
    EXPECT_GT(host.loudest(), 0.35f);
    host->set_volume(ann->id(), 0.25f);
    const float quarter = host.loudest();
    EXPECT_GT(quarter, 0.07f);
    EXPECT_LT(quarter, 0.2f);
    EXPECT_EQ(host->volume(host->id()), 1.0f) << "anyone else's as it comes";
}

TEST_F(CallTest, DefaultVoiceGainAppliesToExistingAndFutureVoiceStreams) {
    Side host;
    host.start(config(), false, false);
    Side ann;
    ann.start(config(RatsUrl{host.address()}), false, false);
    ann.publish_voice();
    ASSERT_TRUE(wait_for([&] { return host.heard_from(ann->id()) >= 25; }));
    EXPECT_GT(host.loudest(), 0.35f);

    host->set_voice_volume(0.0f);
    EXPECT_EQ(host.loudest(), 0.0f) << "existing voice";

    Side bob;
    bob.start(config(RatsUrl{host.address()}), false, false);
    bob.publish_voice();
    ASSERT_TRUE(wait_for([&] { return host.heard_from(bob->id()) >= 25; }));
    EXPECT_EQ(host.loudest(), 0.0f) << "new voice";

    host->set_volume(ann->id(), 0.25f);
    host->set_voice_volume(1.25f);
    EXPECT_FLOAT_EQ(host->volume(ann->id()), 0.25f) << "Ratcast member override";
    EXPECT_FLOAT_EQ(host->volume(bob->id()), 1.25f);
    EXPECT_GT(host.loudest(), 0.35f);
    EXPECT_FLOAT_EQ(host->share_volume(), 1.0f);
}

TEST_F(CallTest, TheSoundWatchedPlaysAsLoudAsThisSideSetsApartFromTheVoices) {
    Side host;
    host.start(config(), false, false);
    Side guest;
    guest.start(config(RatsUrl{host.address()}), false, false);

    // Set before the sound plays: it starts silent, yet played.
    guest->set_share_volume(0.0f);
    EXPECT_EQ(guest->share_volume(), 0.0f);
    host.publish_tone();
    ASSERT_TRUE(wait_for([&] { return guest.told("playing tone") && guest.heard() >= 25; }));
    EXPECT_EQ(guest.loudest(), 0.0f);

    guest->set_share_volume(1.0f);
    EXPECT_GT(guest.loudest(), 0.35f);
    guest->set_share_volume(0.25f);
    const float quarter = guest.loudest();
    EXPECT_GT(quarter, 0.07f);
    EXPECT_LT(quarter, 0.2f);

    // The voices as they come, whatever the share's.
    guest->set_share_volume(0.0f);
    host.publish_voice();
    ASSERT_TRUE(wait_for([&] { return guest.heard_from(host->id()) >= 50; }));
    EXPECT_GT(guest.loudest(), 0.35f);
}

TEST_F(CallTest, PlaysTheScreenOfWhomItWatchesAndReceivesNoOther) {
    VideoEncoderConfig probe;
    probe.width = 160;
    probe.height = 120;
    if (!open_video_encoder(probe)) GTEST_SKIP() << "no AV1 encoder here";

    Side host;
    host.start(config());
    Side ann;
    ann.start(config(RatsUrl{host.address()}));
    ann.publish_pattern(320, 240);
    ann.publish_tone();
    Side bob;
    bob.start(config(RatsUrl{host.address()}));
    bob.publish_pattern(160, 120);
    bob.publish_tone();
    const StreamId pattern = VideoPublisherConfig{}.stream;
    const auto received = [&](Side& from, StreamId stream) {
        const std::optional<IncomingStreamStats> stats =
            host->session().incoming_stats(from->id(), stream);
        return stats && stats->subscribed;
    };
    const auto watching = [&](Side& whom, uint32_t width) {
        const std::optional<ReceivedVideoStats> video = host->video_stats();
        return video && video->peer == whom->id() && video->player.width == width &&
               host->sound_stats() && received(whom, pattern);
    };

    // Nothing chosen: the first offered plays, the other is not received.
    ASSERT_TRUE(wait_for([&] {
        return host->video_stats() && host->sound_stats() && host->session().offered().size() == 4;
    }));
    const bool ann_first = host->video_stats()->peer == ann->id();
    Side& first = ann_first ? ann : bob;
    Side& other = ann_first ? bob : ann;
    const uint32_t other_width = ann_first ? 160 : 320;
    EXPECT_FALSE(received(other, pattern));

    // The other chosen: its pictures and sound play in place of the first's.
    host->watch(other->id());
    ASSERT_TRUE(wait_for([&] { return watching(other, other_width); }));
    EXPECT_TRUE(wait_for([&] { return !received(first, pattern); })) << "the first let go";
    EXPECT_EQ(host.told_times("ended pattern"), 1u);
    EXPECT_EQ(host.told_times("ended tone"), 1u);
    const size_t pictures = host.pictures();
    EXPECT_TRUE(wait_for([&] { return host.pictures() >= pictures + 10; }));

    // Nobody: nothing plays, nothing comes.
    host->watch(std::nullopt);
    EXPECT_FALSE(host->video_stats());
    EXPECT_FALSE(host->sound_stats());
    EXPECT_TRUE(wait_for([&] { return !received(ann, pattern) && !received(bob, pattern); }));

    // Chosen, its share ending leaves nothing playing: another's is not taken.
    host->watch(first->id());
    ASSERT_TRUE(wait_for([&] { return watching(first, ann_first ? 320 : 160); }));
    first->unpublish(pattern);
    ASSERT_TRUE(wait_for([&] { return !host->video_stats(); }));
    std::this_thread::sleep_for(200ms);  // as long as playing the other's would take
    EXPECT_FALSE(host->video_stats());
    EXPECT_TRUE(host->sound_stats()) << "the first's sound goes on";
}

TEST_F(CallTest, TheViewersOfAShareAllPlayItAtOnce) {
    VideoEncoderConfig probe;
    probe.width = 160;
    probe.height = 120;
    if (!open_video_encoder(probe)) GTEST_SKIP() << "no AV1 encoder here";

    Side host;
    host.start(config());
    host.publish_pattern(160, 120);
    host.publish_tone();
    Side ann;
    ann.start(config(RatsUrl{host.address()}));
    Side bob;
    bob.start(config(RatsUrl{host.address()}));

    // Each measures its clock against the host's and says what it needs; the
    // host tells both the most of it.
    const auto together = [](Side& viewer) { return viewer->sync_stats().together; };
    ASSERT_TRUE(wait_for([&] {
        return together(ann) && together(bob) && together(ann) == together(bob);
    })) << ::testing::PrintToString(ann.events());
    for (Side* viewer : {&ann, &bob}) {
        const PlayoutClockStats sync = (*viewer)->sync_stats();
        ASSERT_TRUE(sync.need);
        EXPECT_GE(*sync.together, *sync.need - 5ms) << "covers what each needs, give or take "
                                                       "a clock measured over loopback";
    }

    // One leaves: nobody to be in step with.
    bob.hang_up();
    EXPECT_TRUE(wait_for([&] { return !together(ann); }));
    const size_t pictures = ann.pictures();
    EXPECT_TRUE(wait_for([&] { return ann.pictures() >= pictures + 10; })) << "and plays on";
}

TEST_F(CallTest, WithNothingChosenTheNextOfferedPlaysWhenTheScreenEnds) {
    VideoEncoderConfig probe;
    probe.width = 160;
    probe.height = 120;
    if (!open_video_encoder(probe)) GTEST_SKIP() << "no AV1 encoder here";

    Side host;
    host.start(config());
    Side ann;
    ann.start(config(RatsUrl{host.address()}));
    ann.publish_pattern(160, 120);
    Side bob;
    bob.start(config(RatsUrl{host.address()}));
    bob.publish_pattern(160, 120);
    ASSERT_TRUE(
        wait_for([&] { return host->video_stats() && host->session().offered().size() == 2; }));
    const PeerId first = host->video_stats()->peer;
    Side& sharer = first == ann->id() ? ann : bob;
    Side& next = first == ann->id() ? bob : ann;

    sharer->unpublish(VideoPublisherConfig{}.stream);
    ASSERT_TRUE(wait_for([&] {
        const std::optional<ReceivedVideoStats> video = host->video_stats();
        return video && video->peer == next->id() && video->player.pictures > 0;
    })) << ::testing::PrintToString(host.events());
    EXPECT_EQ(host.told_times("playing pattern"), 2u);
}

// ── A room ──────────────────────────────────────────────────────────────────

TEST_F(CallTest, AScreenShareThatCannotPublishLeavesNothing) {
    Side host;
    host.start(config());
    host.publish_tone();  // stream 2, which the share's sound wants
    const Result<void> shared =
        publish_screen_share(*host,
                             {.pictures = std::make_unique<PatternSource>(PatternConfig{}),
                              .sound = std::make_unique<ToneSource>(ToneConfig{})},
                             {});
    ASSERT_FALSE(shared);
    EXPECT_EQ(shared.error(), Errc::InvalidArgument);
    EXPECT_FALSE(host->session().outgoing_stats(1)) << "the pictures withdrawn";
}

TEST_F(CallTest, AStreamOfferedAgainPlaysAgain) {
    Side host;
    host.start(config());
    host.publish_tone();
    Side guest;
    guest.start(config(RatsUrl{host.address()}), /*pictures=*/false);
    ASSERT_TRUE(wait_for([&] { return guest.heard() >= 10; }));

    host->unpublish(AudioPublisherConfig{}.stream);
    ASSERT_TRUE(wait_for([&] { return guest.told("ended tone"); }));
    EXPECT_FALSE(guest->sound_stats());

    host.publish_tone();
    ASSERT_TRUE(wait_for([&] { return guest.told_times("playing tone") == 2; }))
        << ::testing::PrintToString(guest.events());
    const size_t before = guest.heard();
    EXPECT_TRUE(wait_for([&] { return guest.heard() >= before + 10; }));
}

TEST_F(CallTest, WhatIsNotPlayedIsNotReceived) {
    Side host;
    host.start(config());
    host.publish_tone();
    // No playback at all, as a call that only sends has.
    Result<std::unique_ptr<Call>> silent = Call::start(config(RatsUrl{host.address()}));
    ASSERT_TRUE(silent);
    Side guest;
    guest.start(config(RatsUrl{host.address()}), /*pictures=*/false);
    ASSERT_TRUE(wait_for([&] { return guest.told("playing tone"); }));
    // Two peers, one subscriber: the call that plays nothing was told of the
    // tone but never asked. The guest's request reaches the host in its own
    // time, after the guest has started playing.
    const StreamId tone = AudioPublisherConfig{}.stream;
    EXPECT_TRUE(wait_for([&] { return host->peers().size() == 2; }));
    std::optional<IncomingStreamStats> told;
    EXPECT_TRUE(wait_for([&] {
        told = (*silent)->session().incoming_stats(host->id(), tone);
        return told.has_value();
    }));
    EXPECT_FALSE(told && told->subscribed);
    EXPECT_TRUE(wait_for([&] { return host->session().outgoing_stats(tone)->subscribers == 1; }));
}

TEST_F(CallTest, ASourceThatRunsOutSaysSo) {
    Side host;
    host.start(config());
    ASSERT_TRUE(host->publish(std::make_unique<ShortSound>(), AudioPublisherConfig{.stream = 7}));
    EXPECT_TRUE(wait_for([&] { return host.told("source 7 ended"); }));
    // Published until unpublished: the id is still taken.
    const auto again =
        host->publish(std::make_unique<ShortSound>(), AudioPublisherConfig{.stream = 7});
    ASSERT_FALSE(again);
    EXPECT_EQ(again.error(), Errc::InvalidArgument);
    host->unpublish(7);
    EXPECT_TRUE(host->publish(std::make_unique<ShortSound>(), AudioPublisherConfig{.stream = 7}));
}

TEST_F(CallTest, PublishRefusesNoSourceAndAStreamInUse) {
    Side host;
    host.start(config());
    const auto none = host->publish(std::unique_ptr<AudioSource>{}, AudioPublisherConfig{});
    ASSERT_FALSE(none);
    EXPECT_EQ(none.error(), Errc::InvalidArgument);
    host.publish_tone();
    const auto taken =
        host->publish(std::make_unique<ToneSource>(ToneConfig{}), AudioPublisherConfig{});
    ASSERT_FALSE(taken);
    EXPECT_EQ(taken.error(), Errc::InvalidArgument);
    host->unpublish(99);  // nothing of that id: nothing happens
}
