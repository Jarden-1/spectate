import QtQuick
import QtQuick.Controls

Button {
    id: button
    property bool primary: false
    property bool destructive: false
    property bool selected: false
    property bool compact: false
    implicitHeight: compact ? 44 : 50
    leftPadding: compact ? 9 : 14
    rightPadding: leftPadding
    contentItem: Text {
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        text: button.text
        textFormat: Text.PlainText
        opacity: button.enabled || button.selected ? 1 : .58
        font.pixelSize: button.compact ? 13 : 16
        font.weight: Font.DemiBold
        color: !button.enabled && !button.selected ? "#ccdcd5" : button.destructive ? "#ffcbc6" : button.primary || button.selected ? "#092521" : "#e6efee"
        elide: Text.ElideRight
    }
    background: Rectangle {
        radius: button.compact ? 9 : 13
        color: button.destructive ? (button.down ? "#68413f" : "#442b2c")
            : button.primary || button.selected ? (button.down ? "#68bca7" : "#9ce4cf")
            : button.down ? "#354846" : "#243331"
        border.color: button.visualFocus ? "#9ce4cf" : "#405452"
        border.width: button.visualFocus ? 2 : 1
        opacity: button.enabled || button.selected ? 1 : .45
    }
}
