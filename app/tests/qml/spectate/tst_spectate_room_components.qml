import QtQuick
import QtTest
import "../../../qml/spectate/room" as Room
import "../../../qml/spectate/settings" as Settings

Item {
    id: fixture
    width: 500
    height: 380
    property var applied: []
    property var published
    QtObject {
        id: gameChannel
        function commands() { return [{action: "first", value: ""}, {action: "second", value: "data"}] }
        function publish(body) { fixture.published = JSON.parse(body) }
    }
    Room.SpectateGameBridge {
        id: bridge
        channel: gameChannel
        snapshot: () => ({ commands: fixture.applied })
        onCommandReceived: request => fixture.applied.push(request)
    }

    Settings.SpectateAuxiliarySettings {
        id: settings
        width: 480
        page: "nickname"
        settingsInk: "white"
        testVersion: "0.3.0-dev.50"
        offeredVersion: "0.3.0-dev.51"
        updateMessage: ""
        editingOwnNickname: true
        nicknamePending: false
        nicknameError: ""
        motionEnabled: false
    }
    SignalSpy { id: nickname; target: settings; signalName: "nicknameSubmitted" }

    Room.SpectateRoomLimitPicker {
        id: roomLimit
        y: 250
        live: true
        roomCount: 2
        roomLimit: 4
        selectedLimit: 4
        canChange: true
        settingsInk: "white"
        gameGold: "gold"
        motionEnabled: false
    }
    SignalSpy { id: limit; target: roomLimit; signalName: "limitRequested" }

    TestCase {
        name: "SpectateRoomComponents"
        when: windowShown

        function test_bridge_publishes_after_ordered_commands() {
            bridge.triggered()
            compare(fixture.published.commands, [{action: "first", value: ""}, {action: "second", value: "data"}])
        }

        function test_nickname_page_and_update_reminder_share_their_state() {
            settings.nicknameDraft = "房间昵称"
            const field = findChild(settings, "memberNickname")
            verify(field)
            compare(field.text, "房间昵称")
            findChild(settings, "saveMemberNickname").clicked()
            compare(nickname.count, 1)
            compare(nickname.signalArguments[0][0], "房间昵称")

            settings.page = "update"
            settings.skipUpdateReminder = true
            verify(settings.skipUpdateReminder)
            settings.skipUpdateReminder = false
            verify(!settings.skipUpdateReminder)
        }

        function test_limit_picker_shows_live_status_and_emits_numeric_choice() {
            compare(roomLimit.displayText, "成员 2 / 4")
            roomLimit.chosen("3")
            compare(limit.signalArguments[0][0], 3)
            roomLimit.canChange = false
            verify(!roomLimit.enabled)
        }
    }
}
