import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes

Item {
    id: overlay
    required property rect videoRect
    required property var marks
    required property var frameNow
    required property bool drawing
    property bool canInspect: false
    property bool canInspectMonster: false
    property bool showViewerPointer: false
    property bool inspectEnchants: false
    property string enchantShortcutLabel: "Ctrl"
    property var cardArt: ({})
    signal requestBoardArt(var ids)
    property point cursor: Qt.point(-1, -1)
    readonly property bool showingPicture: videoRect.width > 0 && videoRect.height > 0
    readonly property bool monsterBoardOpen: monsterBoard.visible
    readonly property point pointed: normalized(cursor.x, cursor.y)
    property var inspectedCard: null
    property point lastCursor: Qt.point(-1, -1)
    property double movedAt: 0
    property var points: []
    property var localTrail: []
    readonly property bool hasLocalTrail: localTrail.length > 1
    property bool dragging: false
    property bool moved: false
    property double stroke: 0
    readonly property color laserColor: marks.colors[marks.localColor] ?? marks.colors[0]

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
            flushTrail()
            points = []
            localTrail = []
            paintTrail.stop()
            localInk.points = []
            return
        }
        const previous = localTrail[localTrail.length - 1]
        if (previous && Math.hypot((point.x - previous[0]) * videoRect.width,
                (point.y - previous[1]) * videoRect.height) < 2) return
        const next = [point.x, point.y]
        localTrail = localTrail.concat([next]).slice(-96)
        if (!paintTrail.running) paintTrail.start()
        points = points.length < 12 ? points.concat([next]) : points.slice(0, -1).concat([next])
    }

    function flushTrail() {
        if (points.length > 1 && marks.sendMark("trail", frameNow(), points, stroke))
            points = [points[points.length - 1]]
    }

    function finishTrail() {
        if (!dragging) return
        dragging = false
        paintTrail.stop()
        localInk.points = localTrail
        if (moved) {
            flushTrail()
            if (points.length > 1) relayTrail.restart()
        } else if (points.length) {
            marks.sendMark("point", frameNow(), points, stroke)
            points = []
        }
        fadeTrail.restart()
    }

    onDrawingChanged: if (!drawing) {
        finishTrail()
    } else {
        inspectedCard = null
        monsterBoard.close()
    }
    // Mouse events can arrive much faster than the scene graph can paint.
    Timer {
        id: paintTrail
        interval: 16
        onTriggered: localInk.points = overlay.localTrail
    }
    Timer {
        id: relayTrail
        interval: 80
        onTriggered: {
            overlay.flushTrail()
            if (!overlay.dragging) overlay.points = []
        }
    }
    Timer {
        id: fadeTrail
        interval: overlay.marks.trailDurationMs - overlay.marks.fadeDurationMs
        onTriggered: localInk.opacity = 0
    }
    onCanInspectChanged: if (!canInspect) inspectedCard = null
    onCanInspectMonsterChanged: if (!canInspectMonster) monsterBoard.close()
    onCursorChanged: {
        if (Math.hypot(cursor.x - lastCursor.x, cursor.y - lastCursor.y) >= 3) {
            lastCursor = cursor
            movedAt = Date.now()
            const hovered = normalized(cursor.x, cursor.y)
            if (inspectedCard && marks.cardAt(hovered, frameNow())?.id !== inspectedCard.id)
                inspectedCard = null
        }
    }
    Timer {
        interval: 75
        repeat: true
        running: overlay.canInspect && !overlay.drawing && overlay.inside(overlay.pointed)
        onTriggered: {
            if (Date.now() - overlay.movedAt < 230) return
            overlay.inspectedCard = overlay.marks.cardAt(overlay.pointed, overlay.frameNow())
        }
        onRunningChanged: if (!running) overlay.inspectedCard = null
    }

    Item {
        x: overlay.videoRect.x
        y: overlay.videoRect.y
        width: overlay.videoRect.width
        height: overlay.videoRect.height
        clip: true
        SpectateLaserTrace {
            id: localInk
            anchors.fill: parent
            points: []
            ink: overlay.laserColor
            onOpacityChanged: if (opacity === 0) {
                overlay.localTrail = []
                points = []
            }
            Behavior on opacity {
                enabled: !overlay.dragging
                NumberAnimation { duration: overlay.marks.fadeDurationMs; easing.type: Easing.OutQuad }
            }
        }
        Repeater {
            model: overlay.marks.visibleMarks
            delegate: Item {
                id: event
                required property var modelData
                readonly property var points: modelData.points
                readonly property color ink: overlay.marks.colors[modelData.color] ?? overlay.marks.colors[0]
                readonly property bool dot: modelData.kind === "point"
                readonly property var tip: points[points.length - 1]
                anchors.fill: parent
                opacity: Math.max(0, Math.min(1, (modelData.until - overlay.marks.now) / overlay.marks.fadeDurationMs))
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
                SpectateLaserTrace {
                    anchors.fill: parent
                    points: event.dot ? [] : event.points
                    ink: event.ink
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
        x: overlay.videoRect.x
        y: overlay.videoRect.y
        width: overlay.videoRect.width
        height: overlay.videoRect.height
        clip: true
        visible: overlay.drawing && pointer.containsMouse
        Rectangle {
            x: pointer.mouseX - width / 2
            y: pointer.mouseY - height / 2
            width: 21
            height: width
            radius: width / 2
            color: Qt.alpha(overlay.laserColor, .25)
            border.color: overlay.laserColor
            Rectangle {
                anchors.centerIn: parent
                width: 7
                height: width
                radius: width / 2
                color: "#fff0f2"
                border.color: overlay.laserColor
            }
        }
    }

    MouseArea {
        id: pointer
        x: overlay.videoRect.x
        y: overlay.videoRect.y
        width: overlay.videoRect.width
        height: overlay.videoRect.height
        enabled: overlay.drawing
        hoverEnabled: enabled
        preventStealing: true
        acceptedButtons: Qt.AllButtons
        cursorShape: Qt.BlankCursor
        onPressed: mouse => {
            if (mouse.button !== Qt.LeftButton) return
            overlay.dragging = true
            relayTrail.stop()
            fadeTrail.stop()
            paintTrail.stop()
            localInk.opacity = 1
            localInk.points = []
            overlay.localTrail = []
            overlay.points = []
            overlay.stroke = Date.now()
            overlay.moved = false
            overlay.addPoint(x + mouse.x, y + mouse.y)
        }
        onPositionChanged: mouse => {
            if (!overlay.dragging) return
            overlay.addPoint(x + mouse.x, y + mouse.y)
            if (overlay.hasLocalTrail) {
                overlay.moved = true
                if (!relayTrail.running) {
                    overlay.flushTrail()
                    relayTrail.start()
                }
            }
        }
        onReleased: mouse => {
            if (mouse.button !== Qt.LeftButton || !overlay.dragging) return
            overlay.addPoint(x + mouse.x, y + mouse.y)
            overlay.moved = overlay.moved || overlay.hasLocalTrail
            overlay.finishTrail()
        }
        onCanceled: overlay.finishTrail()
        onWheel: wheel => wheel.accepted = true
    }

    WheelHandler {
        enabled: cardNote.visible && cardNote.scrollLimit > 0
        onWheel: event => cardNote.scrollOffset = Math.min(cardNote.scrollLimit,
            Math.max(0, cardNote.scrollOffset - event.angleDelta.y / 2))
    }

    TapHandler {
        acceptedButtons: Qt.RightButton
        enabled: overlay.canInspectMonster && !overlay.drawing
        onTapped: eventPoint => {
            const point = overlay.normalized(eventPoint.position.x, eventPoint.position.y)
            const encounter = overlay.inside(point) ? overlay.marks.cardAt(point, overlay.frameNow()) : null
            if (encounter?.kind !== "monster") return
            monsterBoard.encounter = encounter
            overlay.requestBoardArt([encounter.artId].concat(monsterBoard.lineup.map(entry => entry?.artId)))
            monsterBoard.open()
        }
    }

    SpectateMonsterBoard {
        id: monsterBoard
        surface: overlay
        cardArt: overlay.cardArt
        formatDetails: value => cardNote.lines(value).slice(0, 8)
            .map(line => cardNote.nativeEffect(line)).join("<br>")
    }

    SpectateCardNote {
        id: cardNote
        parent: monsterBoard.visible ? Overlay.overlay : overlay
        z: monsterBoard.visible ? 10 : 0
        surface: overlay
        videoRect: overlay.videoRect
        cardArt: overlay.cardArt
        boardTile: monsterBoard.visible ? monsterBoard.inspectedTile : null
        card: monsterBoard.visible ? boardTile?.modelData : overlay.inspectedCard
        visible: !overlay.drawing && !!card && (monsterBoard.visible || overlay.canInspect)
        inspectEnchants: overlay.inspectEnchants
        canInspectMonster: overlay.canInspectMonster
        enchantShortcutLabel: overlay.enchantShortcutLabel
    }

    Shape {
        visible: overlay.showViewerPointer && !overlay.drawing
        x: overlay.cursor.x - 1
        y: overlay.cursor.y - 1
        width: 23
        height: 24
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: "#321d0a"
            strokeWidth: 1.8
            fillGradient: LinearGradient {
                y2: 22
                GradientStop { position: 0; color: "#fff8df" }
                GradientStop { position: 1; color: "#dfab59" }
            }
            PathSvg { path: "M 1.5,1.5 L 21,10.5 L 13.5,11.8 L 14.5,19 L 10.4,21 L 8.6,14.1 L 4.2,18.7 Z" }
        }
    }
}
