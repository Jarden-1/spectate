import QtQuick
import QtTest
import "../qml" as Spectate

Item {
    Spectate.SpectateRoomRequest {
        id: operation
        timeoutMs: 35
        createRequest: () => ({
            readyState: 0, status: 0, responseText: "", aborted: false,
            open() {}, setRequestHeader() {}, send() {},
            abort() {
                this.aborted = true
                this.finish(0)
            },
            finish(status) {
                this.status = status
                this.readyState = XMLHttpRequest.DONE
                this.onreadystatechange()
            }
        })
    }
    SignalSpy { id: finished; target: operation; signalName: "completed" }

    TestCase {
        name: "SpectateRoomRequest"
        function cleanup() {
            operation.cancel()
            finished.clear()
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
    }
}
