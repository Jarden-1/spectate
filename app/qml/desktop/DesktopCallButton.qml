import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

/// A button of the call's: round, its icon alone, its name (or `tip`) on
/// hovering. `alarm` paints it red: this side unheard or unhearing.
RoundButton {
    id: callButton
    required property color statusBorder
    property string iconName
    property string tip: text
    property bool alarm: false
    /// A number in its corner: messages unread.
    property int count: 0
    /// A dot in its corner, in this colour: the call's quality.
    property color dot: "transparent"

    Layout.preferredWidth: 52
    Layout.preferredHeight: 52
    topInset: 2
    bottomInset: 2
    leftInset: 2
    rightInset: 2
    display: AbstractButton.IconOnly
    icon.source: Qt.resolvedUrl("../icons/" + iconName + ".svg")
    icon.width: 22
    icon.height: 22
    Material.background: alarm ? Material.color(Material.Red, Material.Shade700) : undefined
    ToolTip.visible: hovered && tip.length > 0
    ToolTip.text: tip
    ToolTip.delay: 300

    Rectangle {
        anchors.right: parent.right
        anchors.top: parent.top
        visible: callButton.count > 0
        width: Math.max(height, unreadLabel.implicitWidth + 8)
        height: 18
        radius: height / 2
        color: Material.color(Material.Red)

        Label {
            id: unreadLabel
            anchors.centerIn: parent
            text: callButton.count > 99 ? "99+" : callButton.count
            font.pixelSize: 11
            font.bold: true
            color: "white"
        }
    }
    DesktopStatusDot {
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 3
        visible: callButton.dot.a > 0
        color: callButton.dot
        border.color: callButton.statusBorder
        border.width: 2
        implicitWidth: 14
        implicitHeight: 14
        radius: 7
    }
}

// ── The start ───────────────────────────────────────────────────────────

// The app's menu, in the corner; a dot for a newer version in place.
