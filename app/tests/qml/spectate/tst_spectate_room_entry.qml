import QtQuick
import QtTest
import "../../../qml/spectate/room" as Room

Item {
    id: fixture

    property var requests: []
    property var acceptedNames: []
    property var rosterResults: []

    function fakeRequest() {
        const request = {
            status: 0, readyState: 0, responseText: "", aborted: false,
            open(method, url) { this.method = method; this.url = url },
            setRequestHeader(name, value) {},
            send(body) { this.body = JSON.parse(body) },
            abort() { this.aborted = true; this.finish(0) },
            finish(status, reply) {
                this.status = status
                this.responseText = reply ? JSON.stringify(reply) : ""
                this.readyState = XMLHttpRequest.DONE
                this.onreadystatechange()
            }
        }
        requests.push(request)
        return request
    }

    Component {
        id: validationComponent
        Room.SpectateNicknameValidation {
            roomApi: "http://localhost"
            currentName: "原昵称"
            createRequest: fixture.fakeRequest
            onNameAccepted: name => fixture.acceptedNames.push(name)
            onRosterFinished: error => fixture.rosterResults.push(error)
        }
    }

    Room.SpectateRoomEntry {
        id: entry
        width: 400
        nickname: "当前昵称"
        opening: false
        canChangeLimit: true
        roomCount: 0
        roomLimit: 4
        selectedLimit: 4
        motionEnabled: false
        settingsInk: "white"
        gameGold: "gold"
    }

    SignalSpy { id: host; target: entry; signalName: "hostRequested" }
    SignalSpy { id: join; target: entry; signalName: "joinRequested" }
    SignalSpy { id: nickname; target: entry; signalName: "nicknameCommitted" }
    SignalSpy { id: limit; target: entry; signalName: "limitRequested" }

    TestCase {
        name: "SpectateRoomEntry"
        when: windowShown

        function init() {
            fixture.requests = []
            fixture.acceptedNames = []
            fixture.rosterResults = []
        }

        function test_form_reports_input_and_respects_opening_state() {
            const roomCode = findChild(entry, "entryRoomCode")
            roomCode.text = "abcd1234"
            roomCode.accepted()
            compare(entry.roomCodeDraft, "abcd1234")
            compare(join.signalArguments[0][0], "abcd1234")
            const joinButton = findChild(entry, "entryJoin")
            joinButton.clicked()
            compare(join.signalArguments[1][0], "abcd1234")
            const hostButton = findChild(entry, "entryHost")
            hostButton.clicked()
            compare(host.count, 1)
            const name = findChild(entry, "entryNickname")
            name.text = "新昵称"
            name.editingFinished()
            compare(nickname.signalArguments[0][0], "新昵称")
            const picker = findChild(entry, "entryRoomLimit")
            picker.chosen("3")
            compare(limit.signalArguments[0][0], 3)
            entry.opening = true
            entry.canChangeLimit = false
            verify(!joinButton.enabled)
            verify(!hostButton.enabled)
            verify(!picker.enabled)
        }

        function test_draft_debounce_sends_only_the_latest_trimmed_name() {
            const check = createTemporaryObject(validationComponent, fixture)
            check.queueDraft("前一个")
            check.queueDraft("  后一个  ")
            compare(requests.length, 0)
            tryVerify(() => requests.length === 1)
            compare(requests[0].url, "http://localhost/nicknames/check")
            compare(requests[0].method, "POST")
            compare(requests[0].body, { name: "后一个" })
            requests[0].finish(200)
            compare(acceptedNames, ["后一个"])
            compare(check.status, "")
        }

        function test_roster_submission_replaces_personal_check_and_keeps_priority() {
            const check = createTemporaryObject(validationComponent, fixture)
            check.submit("个人昵称")
            check.submit("成员入口昵称", true)
            verify(requests[0].aborted)
            verify(check.rosterPending)
            check.queueDraft("稍后输入")
            check.flushDraft()
            compare(requests.length, 2)
            requests[0].finish(200)
            compare(acceptedNames, [])
            requests[1].finish(200)
            compare(acceptedNames, ["成员入口昵称"])
            compare(rosterResults, [""])
            verify(!check.rosterPending)
        }

        function test_leaving_cancels_only_the_roster_check_and_ignores_late_reply() {
            const check = createTemporaryObject(validationComponent, fixture)
            check.submit("成员入口昵称", true)
            check.cancelRosterCheck()
            verify(requests[0].aborted)
            verify(!check.rosterPending)
            requests[0].finish(200)
            compare(acceptedNames, [])
            compare(rosterResults, [])
            check.submit("个人昵称")
            check.cancelRosterCheck()
            verify(!requests[1].aborted)
            requests[1].finish(200)
            compare(acceptedNames, ["个人昵称"])
        }

        function test_timeout_and_reserved_name_report_to_the_correct_entry() {
            const check = createTemporaryObject(validationComponent, fixture, { timeoutMs: 35 })
            check.submit("保留昵称", true)
            requests[0].finish(400, { error: "reserved_nickname" })
            compare(rosterResults, ["这个昵称不可用，请换一个"])
            compare(check.status, "")
            check.submit("另一个昵称")
            tryCompare(check, "status", "昵称校验超时，请重试")
            verify(requests[1].aborted)
            compare(acceptedNames, [])
        }

        function test_unchanged_roster_name_completes_without_request() {
            const check = createTemporaryObject(validationComponent, fixture)
            check.submit("  原昵称  ", true)
            compare(requests.length, 0)
            compare(rosterResults, [""])
        }
    }
}
