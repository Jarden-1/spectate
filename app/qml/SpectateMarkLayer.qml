import QtQuick
import QtQuick.Controls

Item {
    id: layer
    required property rect videoRect
    required property var marks
    required property var frameNow
    required property bool drawing
    property bool canInspect: false
    property point cursor: Qt.point(-1, -1)
    readonly property bool showingPicture: videoRect.width > 0 && videoRect.height > 0
    readonly property point pointed: normalized(cursor.x, cursor.y)
    property var inspectedCard: null
    property point lastCursor: Qt.point(-1, -1)
    property double movedAt: 0
    property var points: []
    property bool dragging: false
    property bool moved: false
    property double stroke: 0
    property double sentAt: 0
    readonly property color laserColor: "#ff674e"

    function normalized(x, y) {
        return showingPicture ? Qt.point((x - videoRect.x) / videoRect.width,
            (y - videoRect.y) / videoRect.height) : Qt.point(-1, -1)
    }

    function inside(point) {
        return point.x >= 0 && point.x <= 1 && point.y >= 0 && point.y <= 1
    }

    function addPoint(x, y) {
        const point = normalized(x, y)
        if (!inside(point)) {
            points = []
            return
        }
        const previous = points.length ? points[points.length - 1] : null
        if (previous && Math.hypot(point.x - previous[0], point.y - previous[1]) < .005) return
        points = points.concat([[point.x, point.y]]).slice(-12)
    }

    function trail(eager) {
        const now = Date.now()
        if (points.length < 2 || now - sentAt < (eager ? 56 : 80)) return
        marks.sendMark("trail", frameNow(), points, stroke)
        sentAt = now
        points = [points[points.length - 1]]
    }

    onDrawingChanged: if (!drawing) {
        points = []
        dragging = false
    } else inspectedCard = null
    onCanInspectChanged: if (!canInspect) inspectedCard = null
    onCursorChanged: {
        if (Math.hypot(cursor.x - lastCursor.x, cursor.y - lastCursor.y) >= 3) {
            lastCursor = cursor
            movedAt = Date.now()
            inspectedCard = null
        }
    }
    Timer {
        interval: 75
        repeat: true
        running: layer.canInspect && !layer.drawing && layer.inside(layer.pointed)
        onTriggered: {
            if (Date.now() - layer.movedAt < 230) return
            layer.inspectedCard = layer.marks.cardAt(layer.pointed, layer.frameNow())
        }
        onRunningChanged: if (!running) layer.inspectedCard = null
    }

    Item {
        x: layer.videoRect.x
        y: layer.videoRect.y
        width: layer.videoRect.width
        height: layer.videoRect.height
        clip: true
        Repeater {
            model: layer.marks.visibleMarks
            delegate: Item {
                id: event
                required property var modelData
                readonly property var points: modelData.points
                readonly property color ink: layer.marks?.colors[modelData.color] || "#ffbe62"
                readonly property bool dot: modelData.kind === "point"
                readonly property var tip: points[points.length - 1]
                anchors.fill: parent
                opacity: Math.max(0, Math.min(1, (modelData.until - (layer.marks?.now || modelData.until)) / (dot ? 400 : 350)))
                Rectangle {
                    visible: event.dot
                    x: event.tip[0] * event.width - width / 2
                    y: event.tip[1] * event.height - height / 2
                    width: 28
                    height: width
                    radius: width / 2
                    color: "transparent"
                    border.width: 2
                    border.color: event.ink
                }
                Repeater {
                    model: event.dot ? 0 : Math.max(0, event.points.length - 1)
                    delegate: Rectangle {
                        required property int index
                        readonly property var first: event.points[index]
                        readonly property var second: event.points[index + 1]
                        readonly property real dx: (second[0] - first[0]) * event.width
                        readonly property real dy: (second[1] - first[1]) * event.height
                        x: first[0] * event.width
                        y: first[1] * event.height - height / 2
                        width: Math.hypot(dx, dy) + 2
                        height: 3
                        radius: 1.5
                        color: event.ink
                        transformOrigin: Item.Left
                        rotation: Math.atan2(dy, dx) * 180 / Math.PI
                    }
                }
                Label {
                    visible: event.modelData.label.length > 0
                    x: Math.max(0, Math.min(event.width - width, event.tip[0] * event.width + 17))
                    y: Math.max(0, event.tip[1] * event.height - height - 8)
                    text: event.modelData.label
                    textFormat: Text.PlainText
                    color: event.ink
                    font.bold: true
                    padding: 4
                    background: Rectangle { radius: 4; color: "#db21160f" }
                }
            }
        }
    }

    Item {
        x: layer.videoRect.x
        y: layer.videoRect.y
        width: layer.videoRect.width
        height: layer.videoRect.height
        clip: true
        visible: layer.drawing && pointer.containsMouse
        Rectangle {
            x: pointer.mouseX - width / 2
            y: pointer.mouseY - height / 2
            width: 21
            height: width
            radius: width / 2
            color: "#48ff412d"
            border.color: "#eaff644d"
            Rectangle {
                anchors.centerIn: parent
                width: 7
                height: width
                radius: width / 2
                color: "#fff5d9"
                border.color: layer.laserColor
            }
        }
    }

    MouseArea {
        id: pointer
        x: layer.videoRect.x
        y: layer.videoRect.y
        width: layer.videoRect.width
        height: layer.videoRect.height
        enabled: layer.drawing
        hoverEnabled: enabled
        preventStealing: true
        acceptedButtons: Qt.AllButtons
        cursorShape: Qt.BlankCursor
        onPressed: mouse => {
            layer.points = []
            layer.stroke = Date.now()
            layer.moved = false
            layer.dragging = mouse.button === Qt.LeftButton
            if (layer.dragging) layer.addPoint(x + mouse.x, y + mouse.y)
        }
        onPositionChanged: mouse => {
            if (!layer.dragging) return
            layer.addPoint(x + mouse.x, y + mouse.y)
            if (layer.points.length > 1) {
                layer.moved = true
                layer.trail(false)
            }
        }
        onReleased: mouse => {
            if (mouse.button !== Qt.LeftButton || !layer.dragging) return
            layer.addPoint(x + mouse.x, y + mouse.y)
            if (layer.moved) layer.trail(true)
            else if (layer.points.length) layer.marks.sendMark("point", layer.frameNow(), layer.points, layer.stroke)
            layer.dragging = false
            layer.points = []
        }
        onCanceled: {
            layer.dragging = false
            layer.points = []
        }
        onWheel: wheel => wheel.accepted = true
    }

    Rectangle {
        visible: layer.canInspect && !layer.drawing && !!layer.inspectedCard
        width: Math.min(300, Math.max(1, layer.width - 16))
        height: note.implicitHeight + 24
        x: Math.max(8, Math.min(layer.width - width - 8, layer.cursor.x + 16))
        y: Math.max(8, Math.min(layer.height - height - 8, layer.cursor.y + 20))
        radius: 6
        color: "#f225180e"
        border.color: "#a47343"
        Column {
            id: note
            x: 12
            y: 12
            spacing: 6
            width: parent.width - 24
            Text {
                visible: !!layer.inspectedCard
                width: parent.width
                text: ["铜", "银", "金", "钻石", "传说"][layer.inspectedCard?.tier] || ""
                textFormat: Text.PlainText
                color: "#e6a871"
                font.pixelSize: 12
            }
            Text {
                width: parent.width
                text: layer.inspectedCard?.name || ""
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: "#ffd19a"
                font.pixelSize: 17
                font.bold: true
            }
            Text {
                width: parent.width
                text: layer.inspectedCard?.details || ""
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: "#f5dfbf"
                font.pixelSize: 14
            }
        }
    }
}
