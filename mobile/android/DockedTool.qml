import QtQuick

Item {
    id: dock
    required property var margins
    required property string symbol
    required property string label
    property bool rightEdge: false
    property real level: .12
    property bool folded: false
    property bool selected: false
    signal activated()
    signal docked(bool right, real verticalLevel)

    width: 46
    height: 46
    readonly property real minX: margins.left + 4
    readonly property real minY: margins.top + 4
    readonly property real maxX: Math.max(minX, parent.width - margins.right - width - 4)
    readonly property real maxY: Math.max(minY, parent.height - margins.bottom - height - 4)
    readonly property real edgeX: rightEdge ? maxX : minX
    readonly property real edgeY: minY + Math.max(0, Math.min(level, 1)) * (maxY - minY)
    property bool moving: false
    property point origin: Qt.point(0, 0)
    property point positionDuringDrag: Qt.point(0, 0)
    x: moving ? positionDuringDrag.x : edgeX
    y: moving ? positionDuringDrag.y : edgeY

    WatchIcon {
        anchors.fill: parent
        symbol: dock.symbol
        text: dock.label
        selected: dock.selected
        tabSide: dock.folded && !dock.moving ? (dock.rightEdge ? "right" : "left") : ""
        onClicked: if (!dock.moving) dock.activated()
    }

    MouseArea {
        id: touch
        anchors.fill: parent
        preventStealing: true
        property point pressPosition: Qt.point(0, 0)
        onPressed: mouse => {
            touch.pressPosition = touch.mapToItem(dock.parent, mouse.x, mouse.y)
            dock.origin = Qt.point(dock.edgeX, dock.edgeY)
            dock.positionDuringDrag = dock.origin
        }
        onPositionChanged: mouse => {
            if (!pressed) return
            const pointer = touch.mapToItem(dock.parent, mouse.x, mouse.y)
            const dx = pointer.x - touch.pressPosition.x
            const dy = pointer.y - touch.pressPosition.y
            if (!dock.moving && Math.hypot(dx, dy) < 9) return
            dock.positionDuringDrag = Qt.point(
                Math.max(dock.minX, Math.min(dock.maxX, dock.origin.x + dx)),
                Math.max(dock.minY, Math.min(dock.maxY, dock.origin.y + dy)))
            dock.moving = true
        }
        onReleased: mouse => {
            if (dock.moving) {
                const right = dock.positionDuringDrag.x - dock.minX > dock.maxX - dock.positionDuringDrag.x
                const heightRange = dock.maxY - dock.minY
                const level = heightRange > 0 ? (dock.positionDuringDrag.y - dock.minY) / heightRange : dock.level
                dock.docked(right, level)
                dock.moving = false
            } else if (mouse.x >= 0 && mouse.x <= width && mouse.y >= 0 && mouse.y <= height) {
                dock.activated()
            }
        }
        onCanceled: dock.moving = false
    }
}
