import QtQuick

MouseArea {
    id: grip
    required property point dockPoint
    required property Window panelWindow
    required property bool revealed
    required property size placementArea
    required property bool motionEnabled
    signal moved(point next)
    implicitWidth: 24
    implicitHeight: 36
    hoverEnabled: true
    cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
    preventStealing: true
    Accessible.name: "拖动面板"
    property point originPointer
    property point originDock
    onPressed: mouse => {
        originPointer = mapToGlobal(mouse.x, mouse.y)
        originDock = dockPoint
    }
    onPositionChanged: mouse => {
        if (!pressed) return
        const pointer = mapToGlobal(mouse.x, mouse.y)
        const area = grip.placementArea
        const horizontalTravel = Math.max(1, area.width - panelWindow.width)
        const verticalTravel = Math.max(1, area.height - panelWindow.height)
        moved(Qt.point(Math.max(0, Math.min(1, originDock.x + (pointer.x - originPointer.x) / horizontalTravel)),
                       Math.max(0, Math.min(1, originDock.y + (pointer.y - originPointer.y) / verticalTravel))))
    }
    function snap() { moved(Qt.point(dockPoint.x < .5 ? 0 : 1, dockPoint.y)) }
    onReleased: Qt.callLater(grip.snap)
    onCanceled: Qt.callLater(grip.snap)
    Grid {
        anchors.centerIn: parent
        columns: 2
        spacing: 3
        opacity: grip.revealed || grip.pressed ? 1 : 0
        visible: opacity > 0
        Behavior on opacity {
            enabled: grip.motionEnabled
            NumberAnimation { duration: 110; easing.type: Easing.OutQuad }
        }
        Repeater {
            model: 6
            Rectangle {
                width: 2
                height: 2
                radius: 1
                color: grip.containsMouse || grip.pressed ? "#ffda96" : "#ac8451"
            }
        }
    }
}
