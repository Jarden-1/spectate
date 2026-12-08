// Contact identity, friendship and group rooms through a loopback rendezvous.

#include "call_controller_fixture.h"

#include <QClipboard>
#include <QDir>
#include <QStringList>
#include <QTemporaryDir>

#include <algorithm>
#include <memory>
#include <optional>
#include <utility>

#include "ratcast/client/rats_url.h"

#include "librats/node/node.h"
#include "librats/subsystems/rendezvous.h"

using namespace ratcast;
using namespace ratcast::app;
using namespace ratcast::app::test;
using namespace std::chrono_literals;
using State = CallController::State;

namespace {

class PeopleAtAServer {
public:
    PeopleAtAServer() : server_(node_config()) {
        librats::Rendezvous::Config serving;
        serving.serve = true;
        server_.add_subsystem(std::make_unique<librats::Rendezvous>(serving));
        EXPECT_TRUE(server_.start());
        EXPECT_TRUE(data_.isValid());
    }
    ~PeopleAtAServer() { server_.stop(); }

    /// The server as CallController::server takes it.
    QString server() const { return QStringLiteral("127.0.0.1:%1").arg(server_.listen_port()); }
    /// `side`'s rooms met at the server.
    void meet(CallController& side) const {
        CallController::Environment env = environment();
        env.server = server();
        env.name = side.name();
        side.setEnvironment(env);
    }

    void start(PeopleController& people, const QString& name) {
        PeopleController::Environment env;
        env.people.data_dir = QDir(data_.path()).filePath(name).toStdString();
        env.people.servers = {{"127.0.0.1", server_.listen_port()}};
        env.people.bind_address = "127.0.0.1";
        env.people.protocol = environment().call.protocol;
        env.people.watch_network = false;
        env.people.dht = false;  // the server alone, as the room
        env.name = name;
        people.setEnvironment(env);
        ASSERT_TRUE(people.ready());
    }

private:
    static librats::NodeConfig node_config() {
        librats::NodeConfig node;
        node.bind_address = "127.0.0.1";
        node.protocol = environment().call.protocol;
        return node;
    }
    librats::Node server_;
    QTemporaryDir data_;
};

TEST_F(CallControllerTest, AMemberIsKnownByWhoseItIsAndAskedToBeAFriend) {
    PeopleAtAServer at;
    PeopleController ann_people;
    PeopleController bob_people;
    at.start(ann_people, "Ann");
    at.start(bob_people, "Bob");
    at.meet(ann_);  // the room rung to met by its secret
    at.meet(bob_);
    ann_.setPeople(&ann_people);
    bob_.setPeople(&bob_people);
    EXPECT_EQ(bob_.name(), "Bob") << "the person's name";

    both_in();
    ASSERT_TRUE(wait_for([&] { return member(bob_, "Ann").value("tag") == ann_people.tag(); }));
    QVariantMap ann = member(bob_, "Ann");
    EXPECT_EQ(ann.value("person"), ann_people.person());
    EXPECT_TRUE(ann.value("befriendable").toBool());
    EXPECT_FALSE(ann.value("isFriend").toBool());

    // Each told as it goes, without looking at the list.
    QStringList told_bob;
    QStringList asking_ann;
    QObject::connect(&bob_people, &PeopleController::friendNews, &bob_people,
                     [&](const QString& notice, const QString&) { told_bob << notice; });
    QObject::connect(&ann_people, &PeopleController::friendNews, &ann_people,
                     [&](const QString&, const QString& asking) { asking_ann << asking; });

    bob_.addFriend(ann.value("peerId").toString());
    EXPECT_TRUE(wait_for([&] { return !member(bob_, "Ann").value("befriendable").toBool(); }))
        << "asked already";
    EXPECT_EQ(told_bob.size(), 1) << "told it was asked, at once";
    ASSERT_TRUE(wait_for([&] { return ann_people.asking() == 1; }));
    ASSERT_TRUE(wait_for([&] { return !asking_ann.isEmpty(); }));
    EXPECT_EQ(asking_ann.front(), bob_people.person()) << "answered from the notice";
    ann_people.accept(bob_people.person());
    EXPECT_TRUE(wait_for([&] { return member(bob_, "Ann").value("isFriend").toBool(); }));
    EXPECT_TRUE(wait_for([&] { return member(ann_, "Bob").value("isFriend").toBool(); }));
    EXPECT_TRUE(wait_for([&] { return told_bob.size() == 2; }));
    EXPECT_TRUE(told_bob.back().contains("Ann")) << told_bob.back().toStdString();

    // How loud Ann is heard is kept for her person, not this node of hers.
    bob_.setVolume(ann.value("peerId").toString(), 0.5);
    EXPECT_TRUE(wait_for([&] { return member(bob_, "Ann").value("volume").toDouble() == 0.5; }));
    bob_.leave();
    ann_.leave();
    ann_.create();
    ASSERT_EQ(ann_.state(), State::InRoom);
    bob_.join(ann_.invites().value(0));
    ASSERT_TRUE(wait_for([&] { return member(bob_, "Ann").value("tag") == ann_people.tag(); }));
    EXPECT_NE(member(bob_, "Ann").value("peerId"), ann.value("peerId")) << "another node of hers";
    EXPECT_EQ(member(bob_, "Ann").value("volume").toDouble(), 0.5);
    bob_.leave();
    ann_.leave();

    // Friends seen online and in a room; one rung joins the other's room.
    const auto friend_of = [](PeopleController& people) {
        const QVariantList friends = people.friends();
        return friends.isEmpty() ? QVariantMap{} : friends.front().toMap();
    };
    ASSERT_TRUE(wait_for([&] { return friend_of(ann_people).value("online").toBool(); }));
    bob_.ring(ann_people.person());
    ASSERT_EQ(bob_.state(), State::InRoom) << "a room made to ring to";
    EXPECT_EQ(bob_people.ringing().value("name"), "Ann");
    EXPECT_TRUE(wait_for([&] { return friend_of(ann_people).value("inRoom").toBool(); }));
    ASSERT_TRUE(wait_for([&] { return ann_people.rings().size() == 1; }));
    const QVariantMap ring = ann_people.rings().front().toMap();
    EXPECT_EQ(ring.value("name"), "Bob");
    ann_.acceptRing(ring.value("id").toString());
    EXPECT_NE(ann_.state(), State::Idle);
    EXPECT_TRUE(wait_for([&] { return member(bob_, "Ann").value("tag") == ann_people.tag(); }));
    EXPECT_TRUE(wait_for([&] { return bob_people.ringing().isEmpty(); })) << "still ringing";
    EXPECT_TRUE(ann_people.rings().isEmpty());
    bob_.leave();
    ann_.leave();
    ann_.setPeople(nullptr);
    bob_.setPeople(nullptr);
}

// A link opened while in a room: its own is told apart from another's, which
// takes this side there only when asked to.
TEST_F(CallControllerTest, ALinkIsToldApartFromTheRoomThisSideIsIn) {
    PeopleAtAServer at;
    PeopleController people;
    at.start(people, "Ann");
    at.meet(ann_);
    ann_.setPeople(&people);

    const QString films = people.makeGroup("Films");
    const QString games = people.makeGroup("Games");
    const auto link_of = [&](const QString& id) {
        for (const QVariant& group : people.groups())
            if (group.toMap().value("id") == id) return group.toMap().value("link").toString();
        return QString{};
    };
    EXPECT_TRUE(ann_.isRoomLink(link_of(films)));
    EXPECT_FALSE(ann_.isRoomLink("no link at all"));
    EXPECT_FALSE(ann_.isThisRoom(link_of(films))) << "in no room";

    ann_.enter(films);
    ASSERT_EQ(ann_.state(), State::InRoom);
    EXPECT_TRUE(ann_.isThisRoom(link_of(films)));
    EXPECT_FALSE(ann_.isThisRoom(link_of(games)));

    ann_.joinInstead("no link at all");
    EXPECT_EQ(ann_.group(), films) << "not left for nowhere";
    ann_.joinInstead(link_of(games));
    ASSERT_EQ(ann_.state(), State::InRoom);
    EXPECT_EQ(ann_.group(), games);
    ann_.leave();

    // A room of nobody's, by each of its links.
    ann_.create();
    ASSERT_EQ(ann_.state(), State::InRoom);
    ASSERT_FALSE(ann_.invites().isEmpty());
    for (const QString& invite : ann_.invites())
        EXPECT_TRUE(ann_.isThisRoom(invite)) << invite.toStdString();
    EXPECT_FALSE(ann_.isThisRoom(link_of(films)));
    ann_.leave();
}

// From the list while in a room: another group's entered in place of it, its
// own a click that changes nothing.
TEST_F(CallControllerTest, AnotherGroupsRoomIsEnteredFromARoom) {
    PeopleAtAServer at;
    PeopleController people;
    at.start(people, "Ann");
    at.meet(ann_);
    ann_.setPeople(&people);

    const QString films = people.makeGroup("Films");
    const QString games = people.makeGroup("Games");
    ann_.create();
    ASSERT_EQ(ann_.state(), State::InRoom);
    ann_.enter(films);
    ASSERT_EQ(ann_.state(), State::InRoom);
    EXPECT_EQ(ann_.group(), films) << "a room of nobody's left for it";

    const QStringList invites = ann_.invites();
    ann_.enter(films);
    EXPECT_EQ(ann_.invites(), invites) << "not left and made again";

    ann_.enter("not a group");
    EXPECT_EQ(ann_.group(), films) << "stayed: nowhere to go";
    ann_.enter(games);
    ASSERT_EQ(ann_.state(), State::InRoom);
    EXPECT_EQ(ann_.group(), games);
    ann_.leave();
}

// A group made is entered at once, its link the room's invite; whoever opens
// the link is in its room too, the group theirs from then on, and sees from
// the list who is there.
TEST_F(CallControllerTest, AGroupsRoomIsEnteredFromTheListAndByItsLink) {
    PeopleAtAServer at;
    PeopleController ann_people;
    PeopleController bob_people;
    at.start(ann_people, "Ann");
    at.start(bob_people, "Bob");
    at.meet(ann_);
    at.meet(bob_);
    ann_.setPeople(&ann_people);
    bob_.setPeople(&bob_people);

    const QString id = ann_people.makeGroup("Films");
    ASSERT_FALSE(id.isEmpty());
    ASSERT_EQ(ann_people.groups().size(), 1);
    const QVariantMap group = ann_people.groups().front().toMap();
    EXPECT_EQ(group.value("name"), "Films");
    EXPECT_TRUE(PeopleController::isGroupLink(group.value("link").toString()));
    ann_.enter(id);
    ASSERT_EQ(ann_.state(), State::InRoom) << "nobody's room, there at once";
    EXPECT_EQ(ann_.group(), id);
    ASSERT_FALSE(ann_.invites().isEmpty());
    EXPECT_EQ(ann_.invites().front(), group.value("link")) << "its link the room's";

    bob_.join(ann_.invites().front());
    EXPECT_EQ(bob_.state(), State::InRoom);
    EXPECT_EQ(bob_.group(), id);
    ASSERT_TRUE(
        wait_for([&] { return !member(bob_, "Ann").isEmpty() && !member(ann_, "Bob").isEmpty(); }));
    const auto bobs = [&] {
        const QVariantList groups = bob_people.groups();
        return groups.isEmpty() ? QVariantMap{} : groups.front().toMap();
    };
    EXPECT_TRUE(wait_for([&] { return bobs().value("name") == "Films"; })) << "told in the room";

    // Seen from the list: Ann in it, Bob out.
    bob_.leave();
    EXPECT_EQ(bob_.group(), "");
    EXPECT_TRUE(wait_for([&] { return bobs().value("present").toInt() == 1; }));
    // Who it is, told by her home node; and, as she shares, a notice.
    const auto here = [&] { return bobs().value("here").toList(); };
    EXPECT_TRUE(wait_for([&] { return here().size() == 1; }));
    EXPECT_EQ(here().value(0).toMap().value("name"), "Ann");
    EXPECT_FALSE(here().value(0).toMap().value("sharing").toBool());
    QStringList told;
    QObject::connect(&bob_people, &PeopleController::shares,
                     [&](const QString& group, const QString& name, const QString& who) {
                         told << group + " " + name + " " + who;
                     });
    ann_.share(false, false);
    ASSERT_TRUE(wait_for([&] { return ann_.sharing(); })) << ann_.notice().toStdString();
    EXPECT_TRUE(wait_for([&] { return here().value(0).toMap().value("sharing").toBool(); }));
    EXPECT_TRUE(wait_for([&] { return told.size() == 1; }));
    EXPECT_EQ(told.value(0), id + " Films Ann");
    bob_.enter(id);
    EXPECT_EQ(bob_.state(), State::InRoom);
    EXPECT_TRUE(wait_for([&] { return !member(bob_, "Ann").isEmpty(); }));
    bob_.leave();
    ann_.leave();
    EXPECT_TRUE(wait_for([&] { return bobs().value("present").toInt() == 0; }));
    ann_.setPeople(nullptr);
    bob_.setPeople(nullptr);
}

// A group's link reset while its members are in its room: the room moves
// with it, each of them there again.
TEST_F(CallControllerTest, AGroupsRoomMovesWithItsLinkReset) {
    PeopleAtAServer at;
    PeopleController ann_people;
    PeopleController bob_people;
    at.start(ann_people, "Ann");
    at.start(bob_people, "Bob");
    at.meet(ann_);
    at.meet(bob_);
    ann_.setPeople(&ann_people);
    bob_.setPeople(&bob_people);

    const QString id = ann_people.makeGroup("Films");
    ann_.enter(id);
    ASSERT_EQ(ann_.state(), State::InRoom);
    const QString old = ann_.invites().value(0);
    bob_.join(old);
    ASSERT_TRUE(
        wait_for([&] { return !member(bob_, "Ann").isEmpty() && !member(ann_, "Bob").isEmpty(); }));

    ann_people.resetGroupLink(id);
    EXPECT_TRUE(wait_for([&] {
        return ann_.state() == State::InRoom && !ann_.invites().isEmpty() &&
               ann_.invites().front() != old;
    }));
    EXPECT_EQ(ann_.group(), id);
    EXPECT_TRUE(wait_for([&] {
        return bob_.state() == State::InRoom && bob_.invites().value(0) == ann_.invites().value(0);
    })) << bob_.invites().value(0).toStdString();
    EXPECT_TRUE(
        wait_for([&] { return !member(bob_, "Ann").isEmpty() && !member(ann_, "Bob").isEmpty(); }));
    bob_.leave();
    ann_.leave();
    ann_.setPeople(nullptr);
    bob_.setPeople(nullptr);
}

}  // namespace
