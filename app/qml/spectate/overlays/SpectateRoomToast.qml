import QtQuick
import QtQuick.Controls.impl

Window {
    required property bool toastEnabled
    required property bool copied
    required property string roomNotice
    required property real gameWidth
    required property bool motionEnabled

    id: toastWindow
    objectName: "spectateCopyToast"
    flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowDoesNotAcceptFocus | Qt.WindowTransparentForInput
    property string note: toastWindow.copied ? "房间号已复制" : toastWindow.roomNotice
    visible: toastEnabled && (note.length > 0 || toast.opacity > 0)
    width: toastWindow.copied ? 154 : Math.min(toastWindow.gameWidth, Math.max(154, toastText.implicitWidth + 30))
    height: 42
    color: "transparent"
    title: "房间号已复制"
    Rectangle {
        id: toast
        anchors.fill: parent
        radius: 10
        color: "#f52c211a"
        border.color: "#ac8451"
        opacity: toastWindow.note.length > 0 ? 1 : 0
        Behavior on opacity {
            enabled: toastWindow.motionEnabled
            NumberAnimation { duration: 125; easing.type: Easing.OutCubic }
        }
        Row {
            anchors.centerIn: parent
            spacing: 8
            IconImage {
                visible: toastWindow.copied
                source: Qt.resolvedUrl("../../icons/check.svg")
                sourceSize.width: 17
                sourceSize.height: 17
                color: "#a4deaf"
            }
            Text {
                id: toastText
                text: toastWindow.note
                width: Math.min(implicitWidth, toastWindow.gameWidth - 30)
                elide: Text.ElideRight
                textFormat: Text.PlainText
                color: "#fff0d7"
                font.pixelSize: 14
            }
        }
    }
}
