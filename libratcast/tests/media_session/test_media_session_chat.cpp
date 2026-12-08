#include "media_session_test_case.h"

#include <string>
#include <vector>

#include "wire/control_codec.h"
#include "wire/message.h"

using namespace ratcast;
using namespace ratcast::test;
using namespace std::chrono_literals;

namespace {

constexpr WallTime kNoon{std::chrono::hours(482'000)};

std::vector<std::string> texts(const std::vector<ChatMessage>& messages) {
    std::vector<std::string> out;
    for (const ChatMessage& m : messages) out.push_back(m.text);
    return out;
}

}  // namespace

TEST_F(MediaSessionTest, WhatIsSaidGoesToEveryPeerByWhoSaidIt) {
    ASSERT_TRUE(sender.session.set_presence({"Ann"}));
    const Result<ChatMessage> hello = sender.session.say("hello\nthere", kNoon);
    ASSERT_TRUE(hello);
    EXPECT_EQ(hello->author, sender.id);
    EXPECT_EQ(hello->name, "Ann");
    EXPECT_EQ(hello->sent, kNoon);
    hub.deliver_all();

    ASSERT_EQ(receiver.said.size(), 1u);
    EXPECT_EQ(receiver.said[0], *hello);
    EXPECT_EQ(receiver.session.chat(), std::vector{*hello});
    EXPECT_EQ(sender.session.chat(), std::vector{*hello});
    EXPECT_TRUE(sender.said.empty()) << "its own is what say() returns";
}

TEST_F(MediaSessionTest, WhatOneSaysAtOnceIsToldApartAndInOrder) {
    ASSERT_TRUE(sender.session.say("one", kNoon));
    ASSERT_TRUE(sender.session.say("two", kNoon));
    ASSERT_TRUE(sender.session.say("three", kNoon - 1s)) << "its clock went back";
    hub.deliver_all();
    const std::vector<ChatMessage> chat = receiver.session.chat();
    EXPECT_EQ(texts(chat), (std::vector<std::string>{"one", "two", "three"}));
    EXPECT_LT(chat[0].sent, chat[1].sent);
    EXPECT_LT(chat[1].sent, chat[2].sent);
}

TEST_F(MediaSessionTest, OneThatComesLaterIsToldWhatWasSaidOnceByEach) {
    ASSERT_TRUE(sender.session.set_presence({"Ann"}));
    ASSERT_TRUE(receiver.session.set_presence({"Bob"}));
    ASSERT_TRUE(sender.session.say("first", kNoon));
    hub.deliver_all();
    ASSERT_TRUE(receiver.session.say("second", kNoon + 1s));
    hub.deliver_all();

    // Ann renamed herself since: what was said keeps the name it was said by.
    ASSERT_TRUE(sender.session.set_presence({"Annie"}));
    Party late(hub, clock, 3);
    connect(sender, late);
    connect(receiver, late);
    hub.deliver_all();

    EXPECT_EQ(texts(late.said), (std::vector<std::string>{"first", "second"}))
        << "told by both, each once";
    EXPECT_EQ(late.session.chat(), sender.session.chat());
    EXPECT_EQ(late.session.chat()[0].author, sender.id);
    EXPECT_EQ(late.session.chat()[0].name, "Ann");
    EXPECT_EQ(late.session.chat()[1].author, receiver.id);
    EXPECT_EQ(late.session.chat()[1].name, "Bob");
    EXPECT_TRUE(sender.said.size() == 1 && receiver.said.size() == 1)
        << "nothing new to those who were there";
}

TEST_F(MediaSessionTest, WhatWasSaidWhileAwayIsToldOnComingBack) {
    receiver.session.on_peer_disconnected(sender.id);
    sender.session.on_peer_disconnected(receiver.id);
    ASSERT_TRUE(sender.session.say("while you were out", kNoon));
    hub.deliver_all();
    EXPECT_TRUE(receiver.said.empty());

    connect(sender, receiver);
    hub.deliver_all();
    EXPECT_EQ(texts(receiver.said), std::vector<std::string>{"while you were out"});

    // A link that lost a race asks again: nothing new.
    sender.session.on_peer_rerouted(receiver.id);
    receiver.session.on_peer_rerouted(sender.id);
    hub.deliver_all();
    EXPECT_EQ(receiver.said.size(), 1u);
    EXPECT_GE(hub.delivered[wire::MessageKind::ChatTold], 2);
}

TEST_F(MediaSessionTest, KeepsTheLastThatWasSaid) {
    Party forgetful(hub, clock, 3, SessionConfig{.chat_kept = 2});
    connect(sender, forgetful);
    for (int i = 0; i < 3; ++i) {
        ASSERT_TRUE(sender.session.say(std::to_string(i), kNoon + std::chrono::seconds(i)));
    }
    hub.deliver_all();
    EXPECT_EQ(texts(forgetful.session.chat()), (std::vector<std::string>{"1", "2"}));
    EXPECT_EQ(sender.session.chat().size(), 3u);
}

TEST_F(MediaSessionTest, NothingIsSaidToNorHeardFromThoseNotEntitled) {
    Party server(hub, clock, 9, SessionConfig{.forwarder = true});
    Party stranger(hub, clock, 8);
    Party picky(hub, clock, 4,
                SessionConfig{.entitled = [&](const PeerId& p) { return p != stranger.id; }});
    ASSERT_TRUE(sender.session.say("before", kNoon));
    for (Party* other : {&server, &stranger}) connect(picky, *other);
    connect(picky, sender);
    hub.deliver_all();
    ASSERT_EQ(texts(picky.said), std::vector<std::string>{"before"});

    ASSERT_TRUE(picky.session.say("to members", kNoon + 1s));
    ASSERT_TRUE(stranger.session.say("let me in", kNoon + 2s));
    hub.deliver_all();
    EXPECT_TRUE(stranger.said.empty()) << "neither told nor said to";
    EXPECT_TRUE(server.said.empty());
    EXPECT_TRUE(server.session.chat().empty()) << "a forwarder keeps nothing";
    EXPECT_EQ(texts(picky.session.chat()), (std::vector<std::string>{"before", "to members"}));
    EXPECT_EQ(server.session.say("hi", kNoon).error(), Errc::Unsupported);

    // A server not known for one yet is asked, and answers nothing.
    EXPECT_EQ(hub.delivered[wire::MessageKind::ChatTold], 1) << "the sender's, to picky";
}

TEST_F(MediaSessionTest, FilesAreToldWithWhatWasSaidAndAskedOfWhoeverHasThem) {
    ChatAttachment file{.name = "cat.jpg", .size = 123'456, .width = 640, .height = 480};
    file.id.fill(42);
    file.preview = {0xFF, 0xD8, 0xFF};
    const Result<ChatMessage> sent = sender.session.say("", kNoon, {file});
    ASSERT_TRUE(sent);
    hub.deliver_all();
    ASSERT_EQ(receiver.said.size(), 1u);
    EXPECT_EQ(receiver.said[0].attachments, std::vector{file});

    // One who comes later is told them too.
    Party late(hub, clock, 3);
    connect(receiver, late);
    hub.deliver_all();
    ASSERT_EQ(late.said.size(), 1u);
    EXPECT_EQ(late.said[0], *sent);

    // And asks for the file of whoever it likes: the session only carries the
    // asking and the answer that there is none.
    ASSERT_TRUE(late.session.ask_file(receiver.id, file.id));
    hub.deliver_all();
    ASSERT_EQ(receiver.files_asked.size(), 1u);
    EXPECT_EQ(receiver.files_asked[0], std::pair(late.id, file.id));
    receiver.session.no_file(late.id, file.id);
    hub.deliver_all();
    ASSERT_EQ(late.no_files.size(), 1u);
    EXPECT_EQ(late.no_files[0], std::pair(receiver.id, file.id));

    EXPECT_EQ(late.session.ask_file(sender.id, file.id).error(), Errc::Unavailable)
        << "not connected";
}

TEST_F(MediaSessionTest, FilesAreNeitherAskedOfNorByThoseNotEntitled) {
    Party server(hub, clock, 9, SessionConfig{.forwarder = true});
    Party stranger(hub, clock, 8);
    Party picky(hub, clock, 4,
                SessionConfig{.entitled = [&](const PeerId& p) { return p != stranger.id; }});
    for (Party* other : {&server, &stranger}) connect(picky, *other);
    FileId id{};
    id.fill(1);
    EXPECT_EQ(picky.session.ask_file(stranger.id, id).error(), Errc::InvalidArgument);
    EXPECT_EQ(server.session.ask_file(picky.id, id).error(), Errc::Unsupported);
    ASSERT_TRUE(stranger.session.ask_file(picky.id, id));
    hub.deliver_all();
    EXPECT_TRUE(picky.files_asked.empty());
}

TEST_F(MediaSessionTest, RefusesToSayWhatIsNotAMessage) {
    EXPECT_EQ(sender.session.say("", kNoon).error(), Errc::InvalidArgument);
    EXPECT_EQ(sender.session.say("bell\a", kNoon).error(), Errc::InvalidArgument);
    EXPECT_EQ(sender.session.say(std::string(ChatMessage::kMaxTextSize + 1, 'a'), kNoon).error(),
              Errc::InvalidArgument);
    EXPECT_TRUE(sender.session.say(std::string(ChatMessage::kMaxTextSize, 'a'), kNoon));
    hub.deliver_all();
    EXPECT_EQ(receiver.said.size(), 1u);
}
