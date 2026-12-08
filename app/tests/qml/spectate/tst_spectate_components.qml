import QtQuick
import QtTest
import "../../../qml/spectate/chat" as Chat
import "../../../qml/spectate/controls" as Controls
import "../../../qml/spectate/room" as Room
import "../../../qml/spectate/settings" as Settings

Item {
    width: 500
    height: 450

    Component {
        id: settingsPane
        Settings.SpectateSettingsPane {
            settingsInk: "white"; settingsAmber: "orange"; gameGold: "gold"
            motionEnabled: false; rowSpacing: 10; devicesListed: false
            hosting: false; practiceChoices: []; canAddPractice: false
            practiceAvailable: false; selectedPractice: 1
            laserShortcut: "Alt"; enchantShortcut: "Ctrl"; activeShortcut: ""; shortcutError: ""
            maxGameVolume: 2; shareResolutions: []; shareFrameRates: []; shareBitrates: []
            recordResolutions: []; recordFormats: []
            testVersion: ""; canCheckUpdate: false; updateMessage: ""
            call: null; preferences: null
        }
    }
    Settings.SpectateNicknameEditor {
        id: nicknameEditor
        width: 320
        motionEnabled: false
    }
    SignalSpy { id: submitted; target: nicknameEditor; signalName: "submitted" }

    Component {
        id: chatBody
        Chat.SpectateChatBody {
            chat: null
            eventLog: null
            draft: ""
            jump: ""
            error: ""
            sendButton: null
        }
    }

    Controls.SpectateSettingsPicker {
        id: picker
        width: 180
        choices: [{ id: "1080", name: "1080p" }, { id: "720", name: "720p" }]
        selected: "1080"
    }

    Room.SpectateRoomSession {
        id: session
        endpoint: ""
        token: ""
        ownsLease: false
        peer: () => ""
    }

    TestCase {
        name: "SpectateComponents"

        when: windowShown

        function test_nicknameCanSaveChineseByClickAndEnter() {
            const input = findChild(nicknameEditor, "memberNickname")
            const button = findChild(nicknameEditor, "saveMemberNickname")
            verify(input)
            verify(button)
            nicknameEditor.draft = "  "
            verify(!button.enabled)
            nicknameEditor.draft = " 月亮观众 "
            verify(button.enabled)
            mouseClick(button)
            compare(submitted.count, 1)
            compare(submitted.signalArguments[0][0], "月亮观众")

            nicknameEditor.draft = "新的昵称"
            nicknameEditor.focusDraft()
            keyClick(Qt.Key_Return)
            compare(submitted.count, 2)
            compare(submitted.signalArguments[1][0], "新的昵称")
            nicknameEditor.pending = true
            verify(!button.enabled)
        }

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
