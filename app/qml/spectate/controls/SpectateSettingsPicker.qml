import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl
import QtQuick.Layouts

ComboBox {
    id: picker
    property color settingsInk: "#f4dec1"
    property color gameGold: "#e6b66e"
    property bool motionEnabled: true
    required property var choices
    required property string selected
    property string defaultChoice: choices.length ? choices[0].id : ""
    property bool quiet: false
    property int minimumMenuWidth: 0
    readonly property int optionHeight: quiet ? 30 : 36
    signal chosen(string deviceId)
    model: choices
    textRole: "name"
    valueRole: "id"
    currentValue: choices.some(choice => choice.id === selected) ? selected : defaultChoice
    implicitHeight: quiet ? 32 : 40
    leftPadding: quiet ? 4 : 11
    rightPadding: quiet ? 23 : 35
    font.family: "Microsoft YaHei UI"
    font.pixelSize: 15
    font.weight: quiet ? Font.Medium : Font.Bold
    contentItem: Text {
        text: picker.displayText
        color: !picker.enabled ? "#9d8b77" : picker.quiet ? picker.settingsInk : "#ffdbad"
        font: picker.font
        style: picker.quiet ? Text.Normal : Text.Outline
        styleColor: "#4b2310"
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
    background: Item {
        SpectatePlate {
            motionEnabled: picker.motionEnabled
            anchors.fill: parent
            visible: !picker.quiet
            corner: 6
            lit: picker.hovered || picker.visualFocus || picker.popup.visible
            faceLight: picker.hovered ? "#66543f" : "#b5333031"
            faceDark: "#ed201b1b"
        }
        Rectangle {
            anchors.fill: parent
            visible: picker.quiet && (picker.hovered || picker.visualFocus || picker.popup.visible)
            radius: 4
            color: "#57402c"
            border.color: picker.visualFocus ? "#c19058" : "transparent"
        }
    }
    indicator: IconImage {
        x: picker.width - width - (picker.quiet ? 5 : 10)
        anchors.verticalCenter: parent.verticalCenter
        width: picker.quiet ? 12 : 16
        height: width
        source: Qt.resolvedUrl("../../icons/chevron.svg")
        rotation: picker.popup.visible ? 180 : 0
        color: picker.quiet ? "#ceb08b" : picker.gameGold
    }
    delegate: ItemDelegate {
        id: option
        required property int index
        readonly property bool selectedOption: picker.currentIndex === index
        readonly property bool emphasized: selectedOption || highlighted || hovered
        width: options.width - (optionsBar.visible ? optionsBar.width + 2 : 0)
        height: picker.optionHeight
        hoverEnabled: true
        leftPadding: 11
        rightPadding: 11
        highlighted: picker.highlightedIndex === index
        text: picker.textAt(index)
        contentItem: Text {
            text: option.text
            color: option.emphasized ? "#ffe2b3" : "#f4bd87"
            font: picker.font
            style: Text.Outline
            styleColor: "#1e110b"
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
        background: Rectangle {
            radius: 2
            border.color: option.highlighted || option.hovered ? "#dea85b" : option.selectedOption ? "#a86c34" : "#654220"
            gradient: Gradient {
                GradientStop { position: 0; color: option.emphasized ? "#704018" : "#402719" }
                GradientStop { position: .12; color: option.emphasized ? "#8b511b" : "#352114" }
                GradientStop { position: .90; color: option.emphasized ? "#653515" : "#2d1b10" }
                GradientStop { position: 1; color: option.emphasized ? "#a36528" : "#503219" }
            }
        }
    }
    popup: Popup {
        id: menu
        property real anchorTop: 0
        readonly property real above: Math.max(0, anchorTop - margins)
        readonly property real below: Math.max(0, picker.Window.height - anchorTop - picker.height - margins)
        readonly property real desiredHeight: picker.count * picker.optionHeight + topPadding + bottomPadding
        readonly property bool opensAbove: desiredHeight > below && above > below
        margins: 4
        padding: 3
        width: Math.max(picker.minimumMenuWidth, picker.width)
        height: Math.min(desiredHeight, opensAbove ? above : below)
        y: opensAbove ? -height : picker.height
        contentItem: ListView {
            id: options
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: menu.visible ? picker.delegateModel : null
            currentIndex: picker.highlightedIndex
            ScrollBar.vertical: ScrollBar {
                id: optionsBar
                policy: size < 1 ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                implicitWidth: 8
                padding: 0
                background: Rectangle { color: "#492e1a"; radius: 2 }
                contentItem: Rectangle {
                    color: optionsBar.pressed || optionsBar.hovered ? "#efb173" : "#cd8a51"
                    radius: 2
                }
            }
        }
        background: SpectatePlate {
            motionEnabled: picker.motionEnabled
            corner: 4
            faceLight: "#432917"
            faceDark: "#29180f"
        }
        onAboutToShow: anchorTop = picker.mapToItem(null, 0, 0).y
        onOpened: if (picker.currentIndex >= 0) options.positionViewAtIndex(picker.currentIndex, ListView.Contain)
    }
    onActivated: chosen(currentValue)
}
