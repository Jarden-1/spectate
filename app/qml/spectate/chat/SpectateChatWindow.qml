import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import "../controls"

Window {
    id: chatWindow
    objectName: "spectateChat"
    required property var chat
    required property var eventLog
    required property string draftText
    required property string jump
    required property string draftError
    required property bool canSend
    required property bool motionEnabled
    signal editDraft(string text)
    signal sendRequested()
    signal hideRequested()
    signal closeRequested()

    flags: Qt.Tool | Qt.FramelessWindowHint
    title: "房间聊天"
    color: "transparent"
    Material.theme: Material.Dark
    Material.accent: "#d5a355"
    Material.foreground: "#f4dec1"
    onActiveChanged: if (active) hostChat.focusMessage()
    onClosing: closeRequested()
    Shortcut { sequence: "Esc"; onActivated: chatWindow.hideRequested() }

    function showMessage() { hostChat.showMessage() }

    SpectatePlate {
        motionEnabled: chatWindow.motionEnabled
        anchors.fill: parent
        corner: 12
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 14
        spacing: 9
        opacity: chatWindow.visible ? 1 : 0
        Behavior on opacity {
            enabled: chatWindow.motionEnabled
            NumberAnimation { duration: 145; easing.type: Easing.OutCubic }
        }
        RowLayout {
            Layout.fillWidth: true
            Label { Layout.fillWidth: true; text: "房间聊天"; font.pixelSize: 18; font.bold: true }
            SpectateRoomIcon {
                motionEnabled: chatWindow.motionEnabled
                glyph: "x"
                text: "关闭聊天"
                compactIcon: true
                onClicked: chatWindow.hideRequested()
            }
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: "#553c2a" }
        SpectateChatBody {
            id: hostChat
            chat: chatWindow.chat
            eventLog: chatWindow.eventLog
            draft: chatWindow.draftText
            jump: chatWindow.jump
            error: chatWindow.draftError
            onEditDraft: text => chatWindow.editDraft(text)
            onSend: chatWindow.sendRequested()
            sendButton: SpectateRoomIcon {
                motionEnabled: chatWindow.motionEnabled
                glyph: "send"
                text: "发送消息"
                compactIcon: true
                enabled: chatWindow.canSend
                onClicked: chatWindow.sendRequested()
            }
            Layout.fillWidth: true
            Layout.fillHeight: true
        }
    }
}
