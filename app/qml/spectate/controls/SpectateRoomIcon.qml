import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl
import QtQuick.Layouts

SpectateActionButton {
    id: shortcut
    required property string glyph
    property real glyphRotation: 0
    property bool selected: false
    property string caption: text
    property bool compactIcon: false
    property bool toolbarAction: false
    property bool showHint: false
    property real microphoneLevel: 0
    property int unread: 0
    highlighted: selected
    implicitWidth: compactIcon ? 40 : 56
    implicitHeight: compactIcon ? 40 : 48
    padding: compactIcon ? 0 : 5
    leftInset: 0
    rightInset: 0
    topInset: 0
    bottomInset: 0
    focusPolicy: Qt.TabFocus
    Accessible.name: text
    Accessible.description: text
    readonly property bool wantsToolbarHint: toolbarAction && showHint && enabled && visible && (hovered || visualFocus)
    transform: Scale {
        origin.x: shortcut.width / 2
        origin.y: shortcut.height / 2
        xScale: shortcut.down ? .96 : 1
        yScale: xScale
        Behavior on xScale {
            enabled: shortcut.motionEnabled
            NumberAnimation { duration: 90; easing.type: Easing.OutQuad }
        }
    }
    background: Item {
        SpectatePlate {
            motionEnabled: shortcut.motionEnabled
            anchors.fill: parent
            corner: 6
            lit: shortcut.visualFocus || shortcut.hovered
            enamel: shortcut.selected
            pressed: shortcut.down
            warmHover: !enamel && shortcut.enabled && shortcut.hovered && !shortcut.down
            faceLight: "#402b1c"
            faceDark: shortcut.down ? "#1b120d" : "#2b1b11"
            opacity: shortcut.enabled && (shortcut.selected || shortcut.visualFocus || shortcut.hovered) ? 1 : 0
            visible: opacity > 0
            Behavior on opacity {
                enabled: shortcut.motionEnabled
                NumberAnimation { duration: 100; easing.type: Easing.OutQuad }
            }
        }
    }
    contentItem: Item {
      ColumnLayout {
        anchors.centerIn: parent
        spacing: 1
        Item {
            id: iconBox
            readonly property int size: shortcut.compactIcon ? 20 : 24
            Layout.preferredWidth: size
            Layout.preferredHeight: size
            Layout.alignment: Qt.AlignHCenter
            implicitWidth: size
            implicitHeight: size
            Rectangle {
                id: micFill
                visible: shortcut.glyph === "mic" && shortcut.microphoneLevel > 0
                property real fillLevel: shortcut.microphoneLevel
                x: iconBox.size * 9 / 24
                y: iconBox.size * 2 / 24
                width: iconBox.size * 6 / 24
                height: iconBox.size * 13 / 24
                radius: width / 2
                Behavior on fillLevel {
                    enabled: shortcut.motionEnabled
                    NumberAnimation { duration: 115; easing.type: Easing.OutQuad }
                }
                gradient: Gradient {
                    GradientStop { position: Math.max(0, 1 - micFill.fillLevel - .05); color: "transparent" }
                    GradientStop { position: 1 - micFill.fillLevel; color: "#76e9b0" }
                }
            }
            IconImage {
                anchors.centerIn: parent
                width: iconBox.size
                height: iconBox.size
                source: Qt.resolvedUrl("../../icons/" + shortcut.glyph + ".svg")
                color: !shortcut.enabled ? "#907c68" : shortcut.down ? "#d6984f"
                    : shortcut.hovered || shortcut.visualFocus ? "#fff0b2"
                    : shortcut.selected ? "#ffe8b8" : "#e7c497"
                Behavior on color {
                    enabled: shortcut.motionEnabled
                    ColorAnimation { duration: 100 }
                }
                sourceSize.width: shortcut.compactIcon ? 20 : 24
                sourceSize.height: shortcut.compactIcon ? 20 : 24
                rotation: shortcut.glyphRotation
            }
            Rectangle {
                visible: shortcut.unread > 0
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.rightMargin: -8
                anchors.topMargin: -7
                radius: height / 2
                height: 14
                width: Math.max(14, unreadCount.implicitWidth + 6)
                color: "#edd2a9"
                Text {
                    id: unreadCount
                    anchors.centerIn: parent
                    text: shortcut.unread > 9 ? "9+" : shortcut.unread
                    color: "#332419"
                    font.pixelSize: 10
                    font.bold: true
                }
            }
        }
        Label {
            visible: !shortcut.compactIcon
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            font.pixelSize: 12
            text: shortcut.caption
            color: "#f4d4a0"
        }
      }
    }
}
