import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: overlay
    required property rect videoRect
    required property var marks
    required property var frameNow
    required property bool drawing
    property bool canInspect: false
    property bool canInspectMonster: false
    property bool inspectEnchants: false
    property string enchantShortcutLabel: "Ctrl"
    property var cardArt: ({})
    signal requestBoardArt(var ids)
    property bool nativePointer: false
    property point cursor: Qt.point(-1, -1)
    property Item mirroredAnnotations: null
    readonly property alias localLaserTrace: localInk
    readonly property alias inspectionNote: cardNote
    readonly property var mirroredNote: mirroredAnnotations?.inspectionNote ?? null
    readonly property bool showingPicture: videoRect.width > 0 && videoRect.height > 0
    readonly property bool monsterBoardOpen: monsterBoard.visible
    readonly property point pointed: normalized(cursor.x, cursor.y)
    property var inspectedCard: null
    property point lastCursor: Qt.point(-1, -1)
    property double movedAt: 0
    property var points: []
    property var previousSegment: []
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
            previousSegment = []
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
        points = points.length < 96 ? points.concat([next]) : points.slice(0, -1).concat([next])
    }

    function flushTrail() {
        if (points.length < 2) return
        // Two six-point segments share an endpoint. Every packet can repair one
        // missing predecessor without changing the 12-point wire format.
        const last = points.length - 1
        const segment = []
        const steps = Math.min(5, last)
        for (let i = 0; i <= steps; ++i)
            segment.push(points[Math.round(i * last / steps)])
        const packet = previousSegment.slice(0, -1).concat(segment)
        if (marks.sendMark("trail", frameNow(), packet, stroke)) {
            previousSegment = segment
            points = [points[last]]
        }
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

    Connections {
        target: overlay.marks
        function onSessionReset() {
            relayTrail.stop()
            paintTrail.stop()
            fadeTrail.stop()
            overlay.dragging = false
            overlay.points = []
            overlay.previousSegment = []
            overlay.localTrail = []
            localInk.points = []
        }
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
        Loader {
            anchors.fill: parent
            active: overlay.mirroredAnnotations !== null
            sourceComponent: SpectateLaserTrace {
                objectName: "spectateMirroredLaserTrace"
                points: overlay.mirroredAnnotations?.localLaserTrace.points ?? []
                ink: overlay.mirroredAnnotations?.localLaserTrace.ink ?? overlay.laserColor
                opacity: overlay.mirroredAnnotations?.localLaserTrace.opacity ?? 0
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
        visible: overlay.drawing && (overlay.nativePointer ? overlay.inside(overlay.pointed) : pointer.containsMouse)
        Rectangle {
            x: (overlay.nativePointer ? overlay.pointed.x * parent.width : pointer.mouseX) - width / 2
            y: (overlay.nativePointer ? overlay.pointed.y * parent.height : pointer.mouseY) - height / 2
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
        cursorShape: overlay.drawing ? Qt.BlankCursor : Qt.ArrowCursor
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
            overlay.previousSegment = []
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
        cardArt: overlay.mirroredNote?.cardArt ?? overlay.cardArt
        boardTile: monsterBoard.visible ? monsterBoard.inspectedTile : null
        card: overlay.mirroredNote ? overlay.mirroredNote.card
            : monsterBoard.visible ? boardTile?.modelData : overlay.inspectedCard
        visible: overlay.mirroredNote
            ? overlay.showingPicture && overlay.mirroredNote.visible && !overlay.mirroredNote.boardTile
            : !overlay.drawing && !!card && (monsterBoard.visible || overlay.canInspect)
        inspectEnchants: overlay.mirroredNote?.inspectEnchants ?? overlay.inspectEnchants
        canInspectMonster: overlay.mirroredNote?.canInspectMonster ?? overlay.canInspectMonster
        enchantShortcutLabel: overlay.mirroredNote?.enchantShortcutLabel ?? overlay.enchantShortcutLabel
    }

}
