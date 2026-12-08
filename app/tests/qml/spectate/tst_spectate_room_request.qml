import QtQuick
import QtTest
import "../../../qml/spectate/room" as Room

Item {
    id: fixture
    property int attemptCount: 0

    function fakeRequest() {
        return {
            readyState: 0, status: 0, responseText: "", aborted: false, headers: {},
            open(method, url) { this.method = method; this.url = url },
            setRequestHeader(name, value) { this.headers[name] = value },
            send(body) { this.body = body ? JSON.parse(body) : undefined },
            abort() {
                this.aborted = true
                this.finish(0)
            },
            finish(status, reply) {
                this.status = status
                this.responseText = reply ? JSON.stringify(reply) : ""
                this.readyState = XMLHttpRequest.DONE
                this.onreadystatechange()
            }
        }
    }

    Room.SpectateRoomRequest {
        id: operation
        timeoutMs: 35
        createRequest: fixture.fakeRequest
    }
    Room.SpectateRoomSession {
        id: session
        endpoint: "http://localhost/rooms/ABCDEFGH"
        token: "test-token"
        ownsLease: false
        peer: () => ""
        timeoutMs: 35
        openTimeoutMs: 35
        createRequest: fixture.fakeRequest
        createJoinAttempt: () => String(++fixture.attemptCount)
    }
    SignalSpy { id: finished; target: operation; signalName: "completed" }
    SignalSpy { id: opened; target: session; signalName: "openCompleted" }
    SignalSpy { id: left; target: session; signalName: "leaveCompleted" }

    TestCase {
        name: "SpectateRoomRequest"
        function cleanup() {
            operation.cancel()
            session.abandonOpening()
            session.cancel()
            session.leaveRequest.cancel()
            finished.clear()
            opened.clear()
            left.clear()
        }

        function test_timeoutLetsNextRequestComplete() {
            operation.send("POST", "http://localhost/rooms/test/session", "token", { peer: "test" })
            const hung = operation.active
            tryCompare(finished, "count", 1)
            verify(hung.aborted)
            compare(finished.signalArguments[0][1], true)
            operation.send("DELETE", "http://localhost/rooms/test", "token")
            const current = operation.active
            hung.finish(200)
            compare(operation.active, current)
            compare(finished.count, 1)
            current.finish(200)
            compare(finished.count, 2)
            compare(finished.signalArguments[1][1], false)
        }

        function test_snapshotValidity() {
            compare(operation.snapshot({ responseText: "<html>" }), null)
            compare(operation.snapshot({ responseText: '{"count": 1, "limit": 0, "peers": []}' }), null)
            compare(operation.snapshot({ responseText: '{"count": 1, "limit": 4, "peers": ["bad"]}' }), null)
            compare(operation.snapshot({ responseText: '{"count": 3, "limit": 2, "peers": []}' }).count, 3)
        }

        function test_createTimeoutThenJoinIgnoresStaleCompletion() {
            const rooms = "http://localhost/rooms"
            verify(session.open(rooms, true, "", {}))
            const stale = session.openRequest.active
            compare(stale.url, rooms)
            compare(stale.headers.Authorization, undefined)
            tryCompare(opened, "count", 1)
            compare(opened.signalArguments[0][3], true)
            verify(stale.aborted)

            verify(session.open(rooms, false, "ABCDEFGH", {}))
            const joining = session.openRequest.active
            compare(joining.url, rooms + "/ABCDEFGH/join")
            stale.finish(201, { code: "ABCDEFGH", token: "old", link: "rats://old", limit: 4, count: 1, peers: [] })
            compare(opened.count, 1)
            joining.finish(200, { token: "new", link: "rats://new", limit: 4, count: 2, peers: [] })
            compare(opened.count, 2)
            compare(opened.signalArguments[1][4].token, "new")
        }

        function test_viewerCanClearOwnNicknameWithoutHostControls() {
            const peerId = "a".repeat(64)
            verify(!session.change("DELETE", "/members/" + peerId))
            verify(session.rename(peerId, null))
            const rename = session.changeRequest.active
            compare(rename.method, "POST")
            compare(rename.headers.Authorization, "Bearer test-token")
            compare(rename.url, session.endpoint + "/members/" + peerId + "/nickname")
            compare(rename.body.name, null)
            verify(!session.rename(peerId, null))
            rename.finish(200, { limit: 4, count: 2, peers: [peerId], nicknames: {} })
            verify(!session.changing)
        }

        function test_leaveHasDeadlineAndAllowsRetry() {
            session.leave()
            const stale = session.leaveRequest.active
            compare(stale.method, "DELETE")
            compare(stale.url, session.endpoint + "/session")
            compare(stale.headers.Authorization, "Bearer test-token")
            verify(!session.open("http://localhost/rooms", true, "", {}))
            tryCompare(left, "count", 1)
            verify(stale.aborted)
            verify(!session.closing)

            session.leave()
            const retry = session.leaveRequest.active
            stale.finish(200)
            compare(left.count, 1)
            retry.finish(200)
            compare(left.count, 2)
        }

        function test_joinTimeoutReusesAttemptOnlyForTheSameRoom() {
            const rooms = "http://localhost/rooms"
            const body = { clientKey: "guest" }
            verify(session.open(rooms, false, "ABCDEFGH", body))
            const original = session.openRequest.active.body.joinAttempt
            tryCompare(opened, "count", 1)
            verify(session.open(rooms, false, "ABCDEFGH", body))
            compare(session.openRequest.active.body.joinAttempt, original)
            session.openRequest.active.finish(200, { token: "guest", link: "rats://room", limit: 4, count: 2, peers: [] })
            verify(session.open(rooms, false, "ABCDEFGH", body))
            verify(session.openRequest.active.body.joinAttempt !== original)
            const next = session.openRequest.active.body.joinAttempt
            session.openRequest.active.finish(0)
            verify(session.open(rooms, false, "BCDEFGHJ", body))
            verify(session.openRequest.active.body.joinAttempt !== next)
        }
    }
}
