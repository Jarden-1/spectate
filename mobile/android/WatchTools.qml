import QtQuick
import QtQuick.Controls

Item {
    id: tools
    required property rect picture
    required property string annotationsUrl
    required property string token
    required property var video
    property var memberName: () => ""
    property bool drawing: false
    property var card: null
    property var pendingInspection: null
    property var points: []
    property var localLine: []
    property double stroke: 0
    property double strokeFrame: 0
    readonly property bool ready: marks.ready

    function frameNow() { return video.submittedCaptureMs() }

    function inspectAt(x, y) {
        if (surface.width <= 0 || surface.height <= 0 || x < 0 || y < 0 ||
                x > surface.width || y > surface.height) return
        const point = Qt.point(x / surface.width, y / surface.height)
        const frame = frameNow()
        card = marks.cardAt(point, frame)
        pendingInspection = !card && frame > 0 ? { point, frame } : null
        if (pendingInspection) retryInspection.restart()
        else retryInspection.stop()
    }

    function appendPoint(x, y) {
        const next = [x / surface.width, y / surface.height]
        if (next[0] < 0 || next[0] > 1 || next[1] < 0 || next[1] > 1) return
        const last = points[points.length - 1]
        if (last && Math.hypot((next[0] - last[0]) * surface.width,
                               (next[1] - last[1]) * surface.height) < 2) return
        points = points.length < 12 ? points.concat([next]) : points.slice(0, 11).concat([next])
        localLine = localLine.concat([next]).slice(-96)
    }

    function flush() {
        if (points.length > 1 && marks.sendMark("trail", frameNow(), points, stroke))
            points = points.slice(-1)
    }

    // A snapshot may arrive shortly after the matching video frame. Never
    // apply a future layout to a tap on an earlier scene.
    Timer {
        id: retryInspection
        interval: 550
        onTriggered: tools.pendingInspection = null
    }

    function resetInk() {
        pendingInspection = null
        points = []
        localLine = []
        relay.stop()
        linger.stop()
    }

    onDrawingChanged: {
        resetInk()
        card = null
    }
    onTokenChanged: {
        resetInk()
        card = null
    }
    onPictureChanged: resetInk()
    onVisibleChanged: if (!visible) pendingInspection = null

    SpectateMarks {
        id: marks
        roomUrl: tools.annotationsUrl
        token: tools.token
        receiving: tools.visible && tools.picture.width > 0
        hosting: false
        showOthers: true
        frameNow: tools.frameNow
        memberName: tools.memberName
        onCardSnapshotsChanged: {
            const pending = tools.pendingInspection
            if (!pending || !tools.visible || tools.card) return
            const hit = cardAt(pending.point, pending.frame)
            if (hit) {
                tools.pendingInspection = null
                tools.card = hit
            }
        }
    }

    Item {
        id: surface
        x: tools.picture.x
        y: tools.picture.y
        width: tools.picture.width
        height: tools.picture.height
        clip: true

        SpectateLaserTrace {
            anchors.fill: parent
            points: tools.localLine
            ink: marks.colors[marks.localColor] ?? marks.colors[0]
        }
        Repeater {
            model: marks.visibleMarks
            delegate: Item {
                id: mark
                required property var modelData
                anchors.fill: parent
                opacity: Math.max(0, Math.min(1, (modelData.until - marks.now) / marks.fadeDurationMs))
                readonly property color ink: marks.colors[modelData.color] ?? marks.colors[0]
                SpectateLaserTrace {
                    anchors.fill: parent
                    visible: mark.modelData.kind === "trail"
                    points: mark.modelData.points
                    ink: mark.ink
                }
                Rectangle {
                    visible: mark.modelData.kind === "point"
                    width: 23
                    height: width
                    radius: width / 2
                    x: mark.modelData.points[0][0] * mark.width - width / 2
                    y: mark.modelData.points[0][1] * mark.height - height / 2
                    border.color: mark.ink
                    border.width: 2
                    color: "transparent"
                }
                Label {
                    visible: text.length > 0
                    text: mark.modelData.label || ""
                    textFormat: Text.PlainText
                    padding: 4
                    font.pixelSize: 13
                    color: "#f0faf5"
                    elide: Text.ElideRight
                    width: Math.min(implicitWidth, Math.max(1, mark.width - 10))
                    x: Math.max(4, Math.min(mark.width - width - 4, mark.modelData.points[0][0] * mark.width + 12))
                    y: Math.max(4, Math.min(mark.height - height - 4, mark.modelData.points[0][1] * mark.height + 8))
                    background: Rectangle { color: "#df152321"; radius: 6 }
                }
            }
        }

        TapHandler {
            enabled: !tools.drawing
            onTapped: point => tools.inspectAt(point.position.x, point.position.y)
        }

        MouseArea {
            id: pen
            anchors.fill: parent
            enabled: tools.drawing && tools.ready
            preventStealing: true
            property point origin
            property bool dragged: false
            onPressed: mouse => {
                tools.resetInk()
                tools.stroke = Date.now()
                tools.strokeFrame = tools.frameNow()
                origin = Qt.point(mouse.x, mouse.y)
                dragged = false
            }
            onPositionChanged: mouse => {
                if (!pressed) return
                if (!dragged) {
                    if (Math.hypot(mouse.x - origin.x, mouse.y - origin.y) < 8) return
                    dragged = true
                    tools.appendPoint(origin.x, origin.y)
                    relay.start()
                }
                tools.appendPoint(mouse.x, mouse.y)
            }
            onReleased: mouse => {
                relay.stop()
                if (dragged) {
                    tools.appendPoint(mouse.x, mouse.y)
                    tools.flush()
                    if (tools.points.length > 1) relay.restart()
                } else {
                    tools.appendPoint(mouse.x, mouse.y)
                    marks.sendMark("point", tools.strokeFrame, tools.points, tools.stroke)
                    tools.points = []
                    tools.inspectAt(mouse.x, mouse.y)
                }
                linger.restart()
            }
            onCanceled: tools.resetInk()
        }
    }

    Timer {
        id: relay
        interval: 70
        repeat: true
        onTriggered: {
            tools.flush()
            if (!pen.pressed) stop()
        }
    }
    Timer { id: linger; interval: 1150; onTriggered: tools.resetInk() }
}
