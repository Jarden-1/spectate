import QtQuick
import QtQuick.Controls
import "../controls"

Window {
    required property bool hintEnabled
    required property Item hoveredCommand
    required property bool motionEnabled

    property Item armedFor: null

    onHoveredCommandChanged: {
        armedFor = null
        if (hoveredCommand) hintDelay.restart()
        else hintDelay.stop()
    }

    id: toolbarHint
    objectName: "spectateToolbarHint"
    flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowTransparentForInput | Qt.WindowDoesNotAcceptFocus
    color: "transparent"
    width: toolbarHintText.implicitWidth
    height: toolbarHintText.implicitHeight
    visible: hintEnabled && !!hoveredCommand && armedFor === hoveredCommand
    Timer {
        id: hintDelay
        interval: 430
        onTriggered: toolbarHint.armedFor = toolbarHint.hoveredCommand
    }
    Label {
        id: toolbarHintText
        anchors.centerIn: parent
        text: toolbarHint.hoveredCommand ? toolbarHint.hoveredCommand.text : ""
        padding: 7
        color: "#ffebcc"
        background: SpectatePlate { corner: 4; motionEnabled: toolbarHint.motionEnabled }
    }
}
