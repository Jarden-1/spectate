import QtQuick
import QtQuick.Controls

Item {
    id: tools
    required property rect picture
    required property string annotationsUrl
    required property string token
    required property var video
    property bool drawing: false
    property var card: null
    property var points: []
    property var localLine: []
    property double stroke: 0
    property double strokeFrame: 0
    readonly property bool ready: marks.ready
    signal emptyCard()

    function frameNow() { return video.submittedCaptureMs() }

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

    function resetInk() {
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

    SpectateMarks {
        id: marks
        roomUrl: tools.annotationsUrl
        token: tools.token
        receiving: tools.visible && tools.picture.width > 0
        hosting: false
        showOthers: true
        frameNow: tools.frameNow
        memberName: () => ""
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
            }
        }

        TapHandler {
            enabled: !tools.drawing
            onTapped: (point) => {
                tools.card = marks.cardAt(Qt.point(point.position.x / surface.width,
                                                  point.position.y / surface.height), tools.frameNow())
                if (!tools.card) tools.emptyCard()
            }
        }

        MouseArea {
            id: pen
            anchors.fill: parent
            enabled: tools.drawing && tools.ready
            preventStealing: true
            onPressed: (mouse) => {
                tools.resetInk()
                tools.stroke = Date.now()
                tools.strokeFrame = tools.frameNow()
                tools.appendPoint(mouse.x, mouse.y)
                relay.start()
            }
            onPositionChanged: (mouse) => {
                if (pressed) tools.appendPoint(mouse.x, mouse.y)
            }
            onReleased: {
                relay.stop()
                if (tools.localLine.length === 1) {
                    marks.sendMark("point", tools.strokeFrame, tools.points, tools.stroke)
                    tools.points = []
                } else {
                    tools.flush()
                    if (tools.points.length > 1) relay.restart()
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
