// CallController in rooms on loopback: one makes a room and others join it by
// its invites or by each other's, each going through its states; everyone
// talking and seen speaking, muted, deafened, once the microphone is
// allowed, the system told of the call meanwhile; anyone sharing (the test
// pattern and a tone standing in for the desktop's screen and sound) and
// stopping while the room goes on, the others watching it or not; cameras,
// each member's in a view of its own; the devices chosen, kept and used at
// once; each listing the others by the names they give; each reporting how
// the call goes; and the ways a share or a join ends without the user.

#include "call_controller_fixture.h"

#include <gtest/gtest.h>

#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QScopeGuard>
#include <QStringList>
#include <QTemporaryDir>
#include <QUrl>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <thread>
#include <utility>
#include <vector>

#include "ratcast/client/rats_url.h"
#include "ratcast/engine/pattern_source.h"
#include "ratcast/engine/tone_source.h"
#include "ratcast/engine/virtual_output.h"
#include "udp_path.h"

#include "librats/node/node.h"
#include "librats/subsystems/rendezvous.h"

using namespace ratcast;
using namespace ratcast::app;
using namespace ratcast::app::test;
using namespace std::chrono_literals;
using State = CallController::State;

namespace {

TEST(DataFolderTest, WhatRoomsNodesKeptIsTakenAwayAndThePersonsStays) {
    QTemporaryDir data;
    ASSERT_TRUE(data.isValid());
    const std::filesystem::path folder(data.path().toStdString());
    std::filesystem::create_directories(folder / "guest");
    std::filesystem::create_directories(folder / "home");
    const std::vector<std::filesystem::path> rooms = {"identity.key", "dht_routing.json",
                                                      "dht_routing_v6.json", "guest/identity.key",
                                                      "guest/dht_routing.json"};
    const std::vector<std::filesystem::path> kept = {"person.key",        "people.json",
                                                     "servers",           "ratcast.log",
                                                     "home/identity.key", "home/dht_routing.json"};
    for (const auto& file : rooms) std::ofstream(folder / file) << "x";
    for (const auto& file : kept) std::ofstream(folder / file) << "x";

    forget_rooms_nodes(data.path());
    for (const auto& file : rooms) EXPECT_FALSE(std::filesystem::exists(folder / file)) << file;
    EXPECT_FALSE(std::filesystem::exists(folder / "guest"));
    for (const auto& file : kept) EXPECT_TRUE(std::filesystem::exists(folder / file)) << file;
    forget_rooms_nodes(data.path());  // nothing more to take: no harm
}

TEST(SpectateDiagnosticsTest, KeepsMediaEvidenceAndExcludesPrivateLogLines) {
    QTemporaryDir data;
    ASSERT_TRUE(data.isValid());
    EXPECT_TRUE(spectate_diagnostic_tail(data.filePath("missing.log")).isEmpty());
    QFile log(data.filePath("ratcast.log"));
    ASSERT_TRUE(log.open(QIODevice::WriteOnly));
    const QByteArray prefix = "[2026-12-06 10:50:24.321] [INFO ] ";
    const auto record = [&](const QByteArray& message) {
        const QByteArray line = prefix + message + '\n';
        EXPECT_EQ(log.write(line), line.size());
    };
    record("[call] 123456ab is \"Private nickname\"");
    record("[qml] chat: Private chat");
    record("[app] opening room https://example.com/private-invite");
    record("[client] recording into D:/Private folder/video.mp4");
    record("[app] opening room");
    record("[app] game audio probe Windows 10.0.18362");
    record(
        "[engine] process audio activation failed: HRESULT 0x88890008 "
        "(AUDCLNT_E_UNSUPPORTED_FORMAT)");
    record("[app] game audio sharing blocked by process isolation");
    record("[app] game audio probe Windows 10.0.18362 Private");
    record("[engine] cannot open Private microphone: HRESULT 0x80004005");
    record("[call] playing window 1 (AV1, 1728x1080) of 123456ab");
    record("[client] stream 1 of 123456ab: first picture 1248 ms after subscribing");
    record("[stats] pictures 1728x1080 85 fps 4.03 Mbit/s lost 32 late 32");
    record("[stats] path 123456ab via 192.0.2.1");
    record("[stats] path 123456ab via 2001:db8::1");
    record("[direct] Room peer 123456ab path direct IPv6");
    record("[direct] Room peer 123456ab path direct IPv6 2001:db8::1");
    record("[qml] Spectate game-video submission FPS 85 1728 1080");
    record("[app] game share video limit 1440p 60 FPS 16 Mbit/s");
    record("[qml] Spectate game-video submission FPS 0 1728 1080 hidden");
    record("[qml] Spectate game-video pending repaint spectateViewerSurface");
    record("[qml] Spectate marks: accepted=8, limited=1, failed=0, skipped=0");
    record(
        "[qml] Spectate marks: shown=6, discarded=2, layout=1, timing=1, mean relay-to-render "
        "ms=82");
    record("[qml] Spectate marks: accepted=8, limited=1, failed=0, skipped=0 Private");
    record("[qml] Spectate laser hold viewer camera true");
    record("[qml] Spectate sharing toolbar collapsed false");
    record("[qml] Spectate laser hold viewer camera true Private");
    record("[call] sending camera 3");
    record("[call] sending voice 4");
    record("[call] playing voice 4 (Opus) of 123456ab");
    record("[client] voice echo reference fell back to room playback");
    record("[client] voice echo reference fell back to room playback Private");
    record("[client] stream 1: playback queue full; using arriving keyframe");
    record(
        "[client] stream 1: playback queue full; requesting keyframe, queued 96, arrival span "
        "4 ms, capture span 395 ms, last decode 12 ms");
    ASSERT_GT(log.write(prefix + "[stats] unfinished"), 0);
    log.close();

    const QString result = spectate_diagnostic_tail(log.fileName());
    EXPECT_TRUE(result.contains("[app] opening room"));
    EXPECT_TRUE(result.contains("game audio probe Windows 10.0.18362"));
    EXPECT_TRUE(result.contains("process audio activation failed: HRESULT 0x88890008"));
    EXPECT_TRUE(result.contains("game audio sharing blocked by process isolation"));
    EXPECT_TRUE(result.contains("playing window 1 (AV1, 1728x1080) of <peer>"));
    EXPECT_TRUE(result.contains("first picture 1248 ms after subscribing"));
    EXPECT_TRUE(result.contains("4.03 Mbit/s lost 32 late 32"));
    EXPECT_TRUE(result.contains("[direct] Room peer <peer> path direct IPv6"));
    EXPECT_TRUE(result.contains("game-video submission FPS 85 1728 1080"));
    EXPECT_TRUE(result.contains("game share video limit 1440p 60 FPS 16 Mbit/s"));
    EXPECT_TRUE(result.contains("game-video submission FPS 0 1728 1080 hidden"));
    EXPECT_TRUE(result.contains("pending repaint spectateViewerSurface"));
    EXPECT_TRUE(result.contains("accepted=8, limited=1, failed=0, skipped=0"));
    EXPECT_TRUE(result.contains("shown=6, discarded=2, layout=1, timing=1"));
    EXPECT_TRUE(result.contains("Spectate laser hold viewer camera true"));
    EXPECT_TRUE(result.contains("sharing toolbar collapsed false"));
    EXPECT_TRUE(result.contains("sending camera 3"));
    EXPECT_TRUE(result.contains("sending voice 4"));
    EXPECT_TRUE(result.contains("playing voice 4 (Opus) of <peer>"));
    EXPECT_TRUE(result.contains("voice echo reference fell back to room playback"));
    EXPECT_TRUE(result.contains("playback queue full; using arriving keyframe"));
    EXPECT_TRUE(
        result.contains("queued 96, arrival span 4 ms, capture span 395 ms, last decode 12 ms"));
    for (const QString& private_text :
         {"Private", "private-invite", "123456ab", "192.0.2.1", "2001:db8::1", "unfinished"})
        EXPECT_FALSE(result.contains(private_text));
}

TEST_F(CallControllerTest, CopiesDiagnosticsForBothRoles) {
    both_in();
    if (HasFatalFailure()) return;

    const QDir profiles = QFileInfo(data_folder()).absoluteDir();
    ASSERT_TRUE(QDir().mkpath(profiles.absolutePath()));
    QTemporaryDir profile(profiles.filePath("spectate-log-test-XXXXXX"));
    ASSERT_TRUE(profile.isValid());
    const QString saved_name = QCoreApplication::applicationName();
    const QScopeGuard restore_name([&] { QCoreApplication::setApplicationName(saved_name); });
    QCoreApplication::setApplicationName(QFileInfo(profile.path()).fileName());
    ASSERT_EQ(QDir(data_folder()).absolutePath(), QDir(profile.path()).absolutePath());

    QFile log(profile.filePath("ratcast.log"));
    ASSERT_TRUE(log.open(QIODevice::WriteOnly));
    ASSERT_GT(log.write("[2026-12-06 10:50:24.321] [INFO ] [app] opening room\n"), 0);
    log.close();
    ASSERT_TRUE(ann_.copySpectateDiagnostics("0.3.0-dev.37", true));
    EXPECT_TRUE(
        QGuiApplication::clipboard()->text().startsWith("Bazaar Spectate 0.3.0-dev.37 · 房主"));
    ASSERT_TRUE(bob_.copySpectateDiagnostics("0.3.0-dev.37", false));
    const QString viewer_log = QGuiApplication::clipboard()->text();
    EXPECT_TRUE(viewer_log.startsWith("Bazaar Spectate 0.3.0-dev.37 · 观众"));
    EXPECT_TRUE(viewer_log.contains("[app] opening room"));
    ASSERT_TRUE(log.remove());
    EXPECT_FALSE(bob_.copySpectateDiagnostics("0.3.0-dev.37", false));
    EXPECT_EQ(QGuiApplication::clipboard()->text(), viewer_log);
}

TEST_F(CallControllerTest, OneMakesARoomAndAnotherJoins) {
    const QString invite = make_room();
    EXPECT_TRUE(invite.startsWith("https://ratcast.app/r/#127.0.0.1:")) << invite.toStdString();
    EXPECT_EQ(members(ann_), 0) << "alone";

    bob_.join(invite);
    EXPECT_EQ(bob_.state(), State::Joining);
    ASSERT_TRUE(wait_for([&] { return bob_.state() == State::InRoom; }));
    EXPECT_TRUE(wait_for([&] { return members(ann_) == 1 && members(bob_) == 1; }));
    EXPECT_FALSE(bob_.invites().isEmpty()) << "any member's link will do";
    EXPECT_TRUE(bob_.notice().isEmpty());

    bob_.leave();
    EXPECT_EQ(bob_.state(), State::Idle);
    EXPECT_EQ(members(bob_), 0);
    EXPECT_TRUE(bob_.invites().isEmpty());
    EXPECT_TRUE(wait_for([&] { return members(ann_) == 0; }));
    EXPECT_EQ(ann_.state(), State::InRoom) << "still in it, for the next to join";
}

TEST_F(CallControllerTest, AThirdJoiningThroughTheSecondMeetsTheFirst) {
    both_in();
    carl_.join(bob_.invites().value(0));
    EXPECT_TRUE(wait_for([&] {
        return members(ann_) == 2 && members(bob_) == 2 && !member(carl_, "Ann").isEmpty() &&
               !member(carl_, "Bob").isEmpty();
    })) << members(ann_)
        << " " << members(bob_) << " " << members(carl_);
}

TEST_F(CallControllerTest, EachListsTheOthersByTheNamesTheyGive) {
    both_in();
    EXPECT_EQ(member(ann_, "Bob").value("peer").toString().size(), 8) << "a short id beside it";
    EXPECT_EQ(id_of(ann_, "Bob").size(), 64);

    bob_.setName(QString("Robert\n\tthe   ") + QString(200, QChar(0x044F)));  // 'я'
    ASSERT_TRUE(wait_for([&] { return member(ann_, "Bob").isEmpty() && members(ann_) == 1; }));
    const QString told = ann_.memberList().get(0).value("name").toString();
    EXPECT_TRUE(told.startsWith("Robert the яя")) << told.toStdString();
    EXPECT_LE(told.toUtf8().size(), qsizetype(Presence::kMaxNameSize));
}

TEST_F(CallControllerTest, WhatIsSaidIsListedByEachAndReadByOneWhoComesLater) {
    both_in();
    const auto at = [](CallController& side, int row, ChatModel::Role role) {
        ChatModel& chat = *side.chat();
        return chat.data(chat.index(row), role);
    };
    EXPECT_TRUE(ann_.say("  hi <b>Bob</b>\r\nsee https://example.com.\x07 "));
    ASSERT_EQ(ann_.chat()->rowCount(), 1);
    EXPECT_TRUE(at(ann_, 0, ChatModel::MineRole).toBool());
    EXPECT_EQ(ann_.chat()->unread(), 0) << "one's own is read";

    ASSERT_TRUE(wait_for([&] { return bob_.chat()->rowCount() == 1; }));
    EXPECT_EQ(at(bob_, 0, ChatModel::TextRole), "hi <b>Bob</b>\nsee https://example.com.");
    EXPECT_EQ(at(bob_, 0, ChatModel::NameRole), "Ann");
    EXPECT_EQ(at(bob_, 0, ChatModel::AuthorRole), id_of(bob_, "Ann"));
    EXPECT_FALSE(at(bob_, 0, ChatModel::MineRole).toBool());
    EXPECT_EQ(bob_.chat()->unread(), 1);
    bob_.chat()->setReading(true);
    EXPECT_EQ(bob_.chat()->unread(), 0);

    EXPECT_TRUE(bob_.say("hello"));
    ASSERT_TRUE(wait_for([&] { return ann_.chat()->rowCount() == 2; }));
    EXPECT_EQ(at(ann_, 1, ChatModel::NameRole), "Bob");
    EXPECT_FALSE(at(ann_, 1, ChatModel::ContinuedRole).toBool()) << "another's";

    // Carl comes later, and reads it all.
    carl_.join(bob_.invites().value(0));
    ASSERT_TRUE(wait_for([&] { return carl_.chat()->rowCount() == 2; }));
    EXPECT_EQ(at(carl_, 0, ChatModel::NameRole), "Ann");
    EXPECT_EQ(at(carl_, 1, ChatModel::TextRole), "hello");
    EXPECT_EQ(carl_.chat()->unread(), 2);

    EXPECT_FALSE(ann_.say(" \n\t "));
    EXPECT_TRUE(ann_.notice().isEmpty()) << "nothing said is no news";
    EXPECT_FALSE(ann_.say(QString(qsizetype(ChatMessage::kMaxTextSize) / 2 + 1, QChar(0x044F))));
    EXPECT_FALSE(ann_.notice().isEmpty()) << "too long for its bytes";
    EXPECT_EQ(ann_.chat()->rowCount(), 2);

    // A new room starts with nothing said.
    ann_.leave();
    ann_.create();
    EXPECT_EQ(ann_.chat()->rowCount(), 0);
}

TEST_F(CallControllerTest, FilesGoWithWhatIsSaidAnImageComingByItself) {
    QTemporaryDir ann_files;
    QTemporaryDir bob_files;
    QTemporaryDir bob_downloads;
    for (auto [side, files] : {std::pair{&ann_, &ann_files}, std::pair{&bob_, &bob_files}}) {
        CallController::Environment env = environment();
        env.call.files_dir = files->path().toStdString();
        env.downloads = bob_downloads.path();
        side->setEnvironment(std::move(env));
    }
    ann_.setName("Ann");
    bob_.setName("Bob");
    both_in();

    // An image and a file of words, as Ann has them.
    QImage red(320, 200, QImage::Format_RGB32);
    red.fill(Qt::red);
    const QString image = QDir(ann_files.path()).filePath("red.png");
    ASSERT_TRUE(red.save(image));
    const QString notes = QDir(ann_files.path()).filePath("notes.txt");
    {
        QFile file(notes);
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        file.write("what to bring\n");
    }
    ann_.attachFiles({QUrl::fromLocalFile(image), QUrl::fromLocalFile(notes),
                      QUrl::fromLocalFile(ann_files.path())});
    EXPECT_FALSE(ann_.notice().isEmpty()) << "a folder is no file";
    ASSERT_EQ(ann_.draftFiles().size(), 2);
    ASSERT_TRUE(wait_for([&] { return ann_.draftReady(); }));
    const QVariantMap drafted = ann_.draftFiles()[0].toMap();
    EXPECT_TRUE(drafted.value("image").toBool());
    EXPECT_EQ(drafted.value("url").toUrl(), QUrl::fromLocalFile(image));

    ASSERT_TRUE(ann_.say(""));
    EXPECT_TRUE(ann_.draftFiles().isEmpty());
    const auto files = [](CallController& side) {
        return side.chat()->data(side.chat()->index(0), ChatModel::AttachmentsRole).toList();
    };
    ASSERT_EQ(files(ann_).size(), 2);
    EXPECT_EQ(files(ann_)[0].toMap().value("status"), "here") << "one's own is";

    // Bob has the image as it comes; the words as he asks.
    ASSERT_TRUE(wait_for([&] { return bob_.chat()->rowCount() == 1; }));
    QVariantMap picture = files(bob_)[0].toMap();
    EXPECT_TRUE(picture.value("image").toBool());
    EXPECT_EQ(picture.value("width"), 320);
    EXPECT_EQ(picture.value("height"), 200);
    EXPECT_TRUE(picture.value("preview").toString().startsWith("data:image/jpeg;base64,"));
    ASSERT_TRUE(wait_for([&] { return files(bob_)[0].toMap().value("status") == "here"; }));
    picture = files(bob_)[0].toMap();
    EXPECT_TRUE(picture.value("url").toString().startsWith(
        QUrl::fromLocalFile(bob_files.path()).toString()))
        << "in the call's folder";
    EXPECT_EQ(QImage(QUrl(picture.value("url").toString()).toLocalFile()).pixelColor(5, 5),
              QColor(Qt::red));

    QVariantMap words = files(bob_)[1].toMap();
    EXPECT_EQ(words.value("status"), "none");
    EXPECT_FALSE(words.value("image").toBool());
    bob_.fetchFile(words.value("id").toString());
    ASSERT_TRUE(wait_for([&] { return files(bob_)[1].toMap().value("status") == "here"; }));
    words = files(bob_)[1].toMap();
    const QString put = QUrl(words.value("url").toString()).toLocalFile();
    EXPECT_EQ(put, QDir(bob_downloads.path()).filePath("notes.txt")) << "among the downloads";
    QFile came(put);
    ASSERT_TRUE(came.open(QIODevice::ReadOnly));
    EXPECT_EQ(came.readAll(), "what to bring\n");

    // A copy of the image among the downloads too, under a name not taken.
    const QString saved = bob_.saveFile(picture.value("id").toString());
    EXPECT_EQ(saved, QDir(bob_downloads.path()).filePath("red.png"));
    EXPECT_TRUE(QFile::exists(saved));
}

TEST_F(CallControllerTest, EveryoneTalksAndIsSeenSpeakingUntilMutedOrDeafened) {
    both_in();
    const auto bob = [&] { return member(ann_, "Bob"); };
    ASSERT_TRUE(wait_for([&] {
        return bob().value("speaking").toBool() && member(bob_, "Ann").value("speaking").toBool();
    })) << "each hears the other's voice";
    EXPECT_TRUE(wait_for([&] { return ann_.speaking() && bob_.speaking(); }));

    bob_.setMuted(true);
    EXPECT_FALSE(bob_.speaking());
    EXPECT_TRUE(wait_for(
        [&] { return bob().value("muted").toBool() && !bob().value("speaking").toBool(); }));
    bob_.setMuted(false);
    EXPECT_TRUE(wait_for([&] { return bob().value("speaking").toBool(); }));

    // Deafened: hears nobody, and nobody hears it, whatever muted says.
    bob_.setDeafened(true);
    EXPECT_FALSE(bob_.muted()) << "the user's own choice, kept";
    EXPECT_TRUE(wait_for([&] {
        return bob().value("deafened").toBool() && bob().value("muted").toBool() &&
               !bob().value("speaking").toBool();
    }));
    bob_.setDeafened(false);
    EXPECT_TRUE(wait_for(
        [&] { return !bob().value("muted").toBool() && bob().value("speaking").toBool(); }));
}

TEST_F(CallControllerTest, RoomVoiceDefaultsToUnityAndUpdatesPlayback) {
    // Ann's speaker, listened to: the loudest it played over a while.
    auto loudest = std::make_shared<std::atomic<float>>(0.0f);
    CallController::Environment ann = environment();
    ann.open_speaker = [loudest](const std::string&) {
        return std::make_unique<VirtualOutput>(
            VirtualOutputConfig{}, [loudest](std::span<const float> samples, Timestamp) {
                float block = 0.0f;
                for (const float sample : samples) block = std::max(block, std::abs(sample));
                float most = loudest->load();
                while (block > most && !loudest->compare_exchange_weak(most, block)) {}
            });
    };
    ann_.setEnvironment(ann);
    ann_.setName("Ann");
    ASSERT_TRUE(ann_.setProperty("gameCompanion", true));
    CallController::Environment bob_source = environment();
    bob_source.voice.processing.gain_control = false;
    bob_.setEnvironment(bob_source);
    bob_.setName("Bob");
    const auto played = [&] {
        wait_for([] { return false; }, 100ms);  // what was pulled before played out
        *loudest = 0.0f;
        wait_for([] { return false; }, 300ms);
        return loudest->load();
    };

    librats::NodeConfig node;
    node.bind_address = "127.0.0.1";
    node.protocol = ann.call.protocol;
    librats::Node server(node);
    librats::Rendezvous::Config serving;
    serving.serve = true;
    server.add_subsystem(std::make_unique<librats::Rendezvous>(serving));
    ASSERT_TRUE(server.start());
    const QString at = QString("127.0.0.1:%1").arg(server.listen_port());
    ann_.setServer(at);
    bob_.setServer(at);
    both_in();
    const QString bob = id_of(ann_, "Bob");
    ASSERT_TRUE(wait_for([&] { return member(ann_, "Bob").value("speaking").toBool(); }));
    EXPECT_DOUBLE_EQ(ann_.roomVoiceVolume(), 1.0);
    EXPECT_EQ(member(ann_, "Bob").value("volume").toDouble(), 1.0);
    EXPECT_EQ(member(bob_, "Ann").value("volume").toDouble(), 1.0);
    const float as_it_comes = played();
    EXPECT_GT(as_it_comes, 0.1f);

    ann_.setRoomVoiceVolume(1.25);
    const float boosted = played();
    EXPECT_GT(boosted, as_it_comes * 1.15f);
    EXPECT_LT(boosted, as_it_comes * 1.35f);

    ann_.setRoomVoiceVolume(0.5);
    const float half = played();
    EXPECT_GT(half, as_it_comes * 0.4f);
    EXPECT_LT(half, as_it_comes * 0.6f);

    ann_.setRoomVoiceVolume(0.0);
    EXPECT_EQ(played(), 0.0f);
    EXPECT_TRUE(member(ann_, "Bob").value("speaking").toBool()) << "still seen speaking";
    EXPECT_FALSE(member(bob_, "Ann").value("muted").toBool()) << "the others know nothing";

    ann_.setRoomVoiceVolume(7.0);
    EXPECT_DOUBLE_EQ(ann_.roomVoiceVolume(), CallController::kMaxVolume);
    ann_.setRoomVoiceVolume(1.0);
    const float restored = played();
    EXPECT_GT(restored, as_it_comes * 0.9f);
    EXPECT_LT(restored, as_it_comes * 1.1f);
}

TEST_F(CallControllerTest, AMemberCutOffIsListedByNameReconnectingUntilBack) {
    CallController::Environment quick = environment();
    quick.call.lost_after = 3s;
    for (CallController* side : {&ann_, &bob_}) side->setEnvironment(quick);
    ann_.setName("Ann");
    bob_.setName("Bob");
    const std::optional<RatsLink> invite = parse_rats_link(make_room().toStdString());
    ASSERT_TRUE(invite);
    ratcast::test::UdpPath path(std::get<librats::HostEndpoint>(invite->url).port);
    bob_.join(QString("rats://127.0.0.1:%1").arg(path.port()));
    ASSERT_TRUE(wait_for([&] { return !member(ann_, "Bob").isEmpty(); }));
    EXPECT_FALSE(member(ann_, "Bob").value("reconnecting").toBool());

    // Cut off: Ann still lists him by name, reconnecting — quiet, then lost and
    // dialed again where he listens, which the dead path does not stand in.
    path.dead = true;
    EXPECT_TRUE(wait_for([&] { return member(ann_, "Bob").value("reconnecting").toBool(); }, 5s));
    EXPECT_TRUE(wait_for([&] {
        const QVariantMap bob = member(ann_, "Bob");
        return !bob.isEmpty() && !bob.value("reconnecting").toBool() && members(ann_) == 1;
    })) << "back";
}

TEST_F(CallControllerTest, WithoutAMicrophoneTheRoomGoesOn) {
    CallController::Environment mute = environment();
    mute.open_microphone = [](const std::string&) { return std::unique_ptr<AudioSource>{}; };
    bob_.setEnvironment(mute);
    bob_.setName("Bob");
    both_in();
    EXPECT_FALSE(bob_.notice().isEmpty());
    EXPECT_TRUE(wait_for([&] { return member(bob_, "Ann").value("speaking").toBool(); }));
    EXPECT_FALSE(member(ann_, "Bob").value("speaking").toBool());
}

TEST_F(CallControllerTest, AMicrophoneNotAllowedIsNotHeardAndTheRoomGoesOn) {
    CallController::Environment refused = environment();
    refused.ask_microphone = [](std::function<void(bool)> allowed) { allowed(false); };
    bob_.setEnvironment(refused);
    bob_.setName("Bob");
    both_in();
    EXPECT_FALSE(bob_.notice().isEmpty());
    EXPECT_TRUE(wait_for([&] { return member(bob_, "Ann").value("speaking").toBool(); }));
    EXPECT_FALSE(member(ann_, "Bob").value("speaking").toBool());
}

TEST_F(CallControllerTest, TheMicrophoneIsHeardOnceAllowedTheSystemToldOfTheCall) {
    std::function<void(bool)> answer;
    CallController::Environment asking = environment();
    asking.ask_microphone = [&](std::function<void(bool)> allowed) { answer = std::move(allowed); };
    asking.enter_call = [] { return std::make_unique<Told>(); };
    bob_.setEnvironment(asking);
    bob_.setName("Bob");
    g_calls_updated = 0;
    both_in();
    EXPECT_EQ(g_calls_told, 1);
    ASSERT_TRUE(answer) << "asked as the room started";
    EXPECT_TRUE(wait_for([&] { return member(bob_, "Ann").value("speaking").toBool(); }));
    EXPECT_FALSE(member(ann_, "Bob").value("speaking").toBool()) << "not before it is allowed";

    std::exchange(answer, {})(true);
    EXPECT_TRUE(wait_for([&] { return member(ann_, "Bob").value("speaking").toBool(); }));
    EXPECT_TRUE(bob_.notice().isEmpty()) << bob_.notice().toStdString();
    EXPECT_EQ(g_calls_updated, 1) << "told it may hear the microphone in the background";

    bob_.leave();
    EXPECT_EQ(g_calls_told, 0);
    // An answer that comes after the room it was asked in is over is dropped.
    bob_.join(address(ann_));
    ASSERT_TRUE(answer);
    bob_.leave();
    answer(false);
    EXPECT_TRUE(bob_.notice().isEmpty()) << bob_.notice().toStdString();
}

TEST_F(CallControllerTest, TheCameraIsSentOnceAllowedAskedAfterTheMicrophone) {
    std::function<void(bool)> microphone;
    std::function<void(bool)> camera;
    auto opened = std::make_shared<std::atomic<int>>(0);
    CallController::Environment asking = environment();
    asking.ask_microphone = [&](std::function<void(bool)> allowed) {
        microphone = std::move(allowed);
    };
    asking.ask_camera = [&](std::function<void(bool)> allowed) { camera = std::move(allowed); };
    asking.enter_call = [] { return std::make_unique<Told>(); };
    asking.open_camera = [opened, open = asking.open_camera](const std::string& device) {
        ++*opened;
        return open(device);
    };
    bob_.setEnvironment(asking);
    bob_.setName("Bob");
    g_calls_updated = 0;

    // On before the room: asked once the microphone is answered, one at a time.
    bob_.setCamera(true);
    both_in();
    ASSERT_TRUE(microphone);
    EXPECT_FALSE(camera) << "asked while the microphone is";
    std::exchange(microphone, {})(true);
    ASSERT_TRUE(camera);

    // Refused: off, said so, never opened.
    std::exchange(camera, {})(false);
    EXPECT_FALSE(bob_.camera());
    EXPECT_FALSE(bob_.notice().isEmpty());
    EXPECT_EQ(*opened, 0);

    // Turned off while asked: that answer is not this turning on's.
    bob_.setCamera(true);
    ASSERT_TRUE(camera);
    bob_.setCamera(false);
    std::exchange(camera, {})(true);
    EXPECT_EQ(*opened, 0);

    // Allowed: opened, the system told it may be seen in the background.
    const int updated = g_calls_updated;
    bob_.setCamera(true);
    ASSERT_TRUE(camera);
    std::exchange(camera, {})(true);
    EXPECT_EQ(*opened, 1);
    EXPECT_EQ(g_calls_updated, updated + 1);
    EXPECT_TRUE(wait_for([&] { return member(ann_, "Bob").value("camera").toBool(); }));
}

TEST_F(CallControllerTest, ARoomLeftIsKeptToReturnTo) {
    QTemporaryDir kept;
    ASSERT_TRUE(kept.isValid());
    const QString settings_file = kept.filePath("ratcast.conf");
    const auto keeping = [&](const QString& file) {
        CallController::Environment environment = ::environment();
        environment.settings = [file] {
            return std::make_unique<QSettings>(file, QSettings::IniFormat);
        };
        return environment;
    };
    ann_.setEnvironment(keeping(settings_file));
    ann_.setName("Ann");
    EXPECT_TRUE(ann_.recentRooms().isEmpty());

    // Nobody came: nothing to return to.
    ann_.create();
    ASSERT_EQ(ann_.state(), State::InRoom);
    ann_.leave();
    EXPECT_TRUE(ann_.recentRooms().isEmpty());

    bob_.setEnvironment(keeping(kept.filePath("bob.conf")));
    bob_.setName("Bob");
    both_in();
    const QString secret = ann_.invites().value(0);
    const QString by_address = address(ann_);
    ann_.leave();
    // Bob came by Ann's address: back by it, while she is there.
    bob_.leave();
    ASSERT_EQ(bob_.recentRooms().size(), 1);
    EXPECT_EQ(bob_.recentRooms()[0].toMap().value("link"), by_address);
    EXPECT_EQ(bob_.recentRooms()[0].toMap().value("names").toStringList(), QStringList{"Ann"});
    bob_.forgetRoom(by_address);
    ASSERT_EQ(ann_.recentRooms().size(), 1);
    QVariantMap room = ann_.recentRooms()[0].toMap();
    EXPECT_EQ(room.value("link"), secret) << "by its secret";
    EXPECT_EQ(room.value("names").toStringList(), QStringList{"Bob"});
    EXPECT_LE(room.value("left").toDateTime().secsTo(QDateTime::currentDateTimeUtc()), 5);

    // Back by it, nobody met there (no server here to meet at): kept as it was.
    ann_.join(secret);
    EXPECT_EQ(ann_.state(), State::Joining);
    ann_.leave();
    ASSERT_EQ(ann_.recentRooms().size(), 1);
    EXPECT_EQ(ann_.recentRooms()[0].toMap().value("left"), room.value("left"));

    // Kept for the next run.
    carl_.setEnvironment(keeping(settings_file));
    ASSERT_EQ(carl_.recentRooms().size(), 1);
    room = carl_.recentRooms()[0].toMap();
    EXPECT_EQ(room.value("link"), secret);
    EXPECT_EQ(room.value("names").toStringList(), QStringList{"Bob"});

    carl_.forgetRoom(secret);
    EXPECT_TRUE(carl_.recentRooms().isEmpty());
    EXPECT_TRUE(QSettings(settings_file, QSettings::IniFormat).childGroups().isEmpty());
}

TEST_F(CallControllerTest, EachSideReportsHowTheCallGoes) {
    const auto titles = [](const CallController& side) {
        QStringList titles;
        for (const QVariant& section : side.stats()) {
            titles.push_back(section.toMap().value("title").toString());
        }
        return titles;
    };
    int reports = 0;
    QObject::connect(&bob_, &CallController::statsChanged, [&] { ++reports; });
    bob_.setStatsEvery(1);
    testing::internal::CaptureStdout();
    both_in();
    ann_.share(false, true);
    ASSERT_TRUE(wait_for([&] {
        return titles(bob_).contains("Pictures") && titles(ann_).contains("Sent: screen") &&
               reports >= 2;
    })) << titles(bob_).join(", ").toStdString()
        << " / " << titles(ann_).join(", ").toStdString();
    const std::string printed = testing::internal::GetCapturedStdout();

    // The call first, with its CPU; a quality, and a line a part printed.
    EXPECT_EQ(titles(bob_).value(0), "Call");
    const QVariantMap call = bob_.stats().value(0).toMap();
    EXPECT_EQ(call.value("rows").toList().value(0).toMap().value("label").toString(), "CPU");
    EXPECT_FALSE(bob_.quality().isEmpty());
    EXPECT_NE(printed.find("[   1s] "), std::string::npos) << printed;
    EXPECT_NE(printed.find("voice "), std::string::npos) << printed;
    EXPECT_TRUE(ann_.statsEvery() == 0 && bob_.statsEvery() == 1);

    bob_.leave();
    EXPECT_TRUE(bob_.stats().isEmpty());
    EXPECT_TRUE(bob_.quality().isEmpty());
}

TEST_F(CallControllerTest, ARoomIsMetAtTheServerNamedWhichIsNoMember) {
    ann_.setServer("not a server:");
    ann_.create();
    EXPECT_EQ(ann_.state(), State::Idle);
    EXPECT_FALSE(ann_.notice().isEmpty());

    librats::NodeConfig node;
    node.bind_address = "127.0.0.1";
    node.protocol = environment().call.protocol;
    librats::Node server(node);
    librats::Rendezvous::Config serving;
    serving.serve = true;
    server.add_subsystem(std::make_unique<librats::Rendezvous>(serving));
    ASSERT_TRUE(server.start());
    const QString at = QString("127.0.0.1:%1").arg(server.listen_port());
    ann_.setServer(at);
    bob_.setServer(at);
    both_in();
    ASSERT_TRUE(wait_for([&] { return server.peer_count() == 2; }));
    std::this_thread::sleep_for(300ms);
    EXPECT_EQ(members(ann_), 1);
    EXPECT_EQ(members(bob_), 1);
    bob_.leave();
    ann_.leave();
    server.stop();
}

// A link that names a server has whoever joins by it meet there, though it
// named none itself; one whose server is no server is no link.
TEST_F(CallControllerTest, ALinksServerIsMetAtByWhoeverJoinsByIt) {
    librats::NodeConfig node;
    node.bind_address = "127.0.0.1";
    node.protocol = environment().call.protocol;
    librats::Node server(node);
    librats::Rendezvous::Config serving;
    serving.serve = true;
    server.add_subsystem(std::make_unique<librats::Rendezvous>(serving));
    ASSERT_TRUE(server.start());

    const QString room = make_room();
    bob_.join(room + "?via=not a server:");
    EXPECT_EQ(bob_.state(), State::Idle);
    EXPECT_FALSE(bob_.notice().isEmpty());
    bob_.join(room + QString("?via=127.0.0.1:%1").arg(server.listen_port()));
    // Bob is met there; Ann may be too, by then, having heard of it from him.
    const auto at_server = [&](const QString& id) {
        for (const librats::PeerInfo& peer : server.peers())
            if (QString::fromStdString(peer.id.to_hex()) == id) return true;
        return false;
    };
    ASSERT_TRUE(wait_for([&] { return members(ann_) == 1 && at_server(id_of(ann_, "Bob")); }));
    bob_.leave();
    ann_.leave();
    server.stop();
}

// A room is made once: its link is its secret, and the next room's another —
// whoever had this one's is not let into that.
TEST_F(CallControllerTest, EachRoomMadeHasALinkOfItsOwn) {
    ann_.create();
    ASSERT_EQ(ann_.state(), State::InRoom);
    const QString first = ann_.invites().value(0);
    const std::optional<RatsLink> link = parse_rats_link(first.toStdString());
    ASSERT_TRUE(link) << first.toStdString();
    EXPECT_TRUE(std::holds_alternative<RoomSecret>(link->url)) << first.toStdString();
    ann_.leave();
    ann_.create();
    ASSERT_EQ(ann_.state(), State::InRoom);
    EXPECT_NE(ann_.invites().value(0), first);
}

TEST_F(CallControllerTest, ALinkThatIsNoneIsRefused) {
    bob_.join("http://example.org");
    EXPECT_EQ(bob_.state(), State::Idle);
    EXPECT_FALSE(bob_.notice().isEmpty());
}

}  // namespace

int main(int argc, char** argv) {
    // Nothing is drawn: no display needed.
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
