import QtQuick
import QtTest
import "../qml" as Spectate

Item {
    width: 500
    height: 450

    Component {
        id: settingsPane
        Spectate.SpectateSettingsPane { room: null; call: null; preferences: null }
    }
    Component {
        id: chatBody
        Spectate.SpectateChatBody {
            chat: null
            eventLog: null
            draft: ""
            jump: ""
            error: ""
            sendButton: null
        }
    }

    Spectate.SpectateSettingsPicker {
        id: picker
        width: 180
        choices: [{ id: "1080", name: "1080p" }, { id: "720", name: "720p" }]
        selected: "1080"
    }

    Spectate.SpectateRoomSession {
        id: session
        endpoint: ""
        token: ""
        ownsLease: false
        peer: () => ""
    }

    TestCase {
        name: "SpectateComponents"

        function test_settingsPickerAndDisconnectedSession() {
            compare(settingsPane.status, Component.Ready)
            compare(chatBody.status, Component.Ready)
            compare(picker.currentText, "1080p")
            picker.selected = "720"
            compare(picker.currentText, "720p")
            session.poll()
            session.change("POST", "", { limit: 2 })
            compare(session.changing, false)
        }
    }
}
