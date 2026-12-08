import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../controls"

ColumnLayout {
    id: entry
    required property string nickname
    required property bool opening
    required property bool canChangeLimit
    required property int roomCount
    required property int roomLimit
    required property int selectedLimit
    required property bool motionEnabled
    required property color settingsInk
    required property color gameGold
    readonly property alias roomCodeDraft: invite.text

    signal nicknameCommitted(string nickname)
    signal joinRequested(string roomCode)
    signal hostRequested()
    signal limitRequested(int limit)

    Label { text: "你的昵称" }
    TextField {
        objectName: "entryNickname"
        Layout.fillWidth: true
        text: entry.nickname
        maximumLength: 32
        placeholderText: "输入昵称"
        onEditingFinished: entry.nicknameCommitted(text)
    }
    RowLayout {
        Layout.fillWidth: true
        TextField {
            id: invite
            objectName: "entryRoomCode"
            Layout.fillWidth: true
            maximumLength: 8
            placeholderText: "朋友的房间号"
            onAccepted: entry.joinRequested(text)
        }
        SpectateActionButton {
            objectName: "entryJoin"
            text: "加入房间"
            enabled: !entry.opening
            motionEnabled: entry.motionEnabled
            onClicked: entry.joinRequested(invite.text)
        }
    }
    RowLayout {
        Layout.alignment: Qt.AlignRight
        Layout.topMargin: 8
        SpectateRoomLimitPicker {
            objectName: "entryRoomLimit"
            live: false
            roomCount: entry.roomCount
            roomLimit: entry.roomLimit
            selectedLimit: entry.selectedLimit
            canChange: entry.canChangeLimit
            motionEnabled: entry.motionEnabled
            settingsInk: entry.settingsInk
            gameGold: entry.gameGold
            onLimitRequested: limit => entry.limitRequested(limit)
        }
        SpectateActionButton {
            objectName: "entryHost"
            Layout.preferredHeight: 40
            text: "创建房间"
            highlighted: true
            enabled: !entry.opening
            motionEnabled: entry.motionEnabled
            onClicked: entry.hostRequested()
        }
    }
    Item { Layout.fillHeight: true }
}
