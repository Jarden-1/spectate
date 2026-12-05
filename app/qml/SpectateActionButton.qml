import QtQuick
import QtQuick.Controls

Button {
    id: control
    property bool motionEnabled: true
    property bool destructive: false
    implicitHeight: 33
    padding: 8
    leftPadding: 12
    rightPadding: 12
    font.bold: true
    contentItem: Text {
        text: control.text
        font: control.font
        color: control.enabled ? (control.highlighted ? "#ffebbe" : "#f4d4a0") : "#8c7b6b"
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
    background: SpectatePlate {
        motionEnabled: control.motionEnabled
        corner: 6
        lit: control.enabled && (control.hovered || control.visualFocus)
        enamel: control.highlighted && !control.destructive
        pressed: control.down
        warmHover: !enamel && control.enabled && control.hovered && !control.down
        faceLight: control.destructive ? "#753822" : "#46301e"
        faceDark: control.down ? "#1c120c" : control.destructive ? "#392017" : "#241710"
    }
}
