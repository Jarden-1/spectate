import QtQuick
import QtQuick.Controls
import Ratcast.Video
import "../annotations"

Window {
    id: viewerSurface
    objectName: "spectateViewerSurface"
    required property bool watching
    required property bool routeCloseToRoom
    required property var marks
    required property bool drawing
    required property bool inspectCards
    required property bool inspectEnchants
    required property string enchantShortcutLabel
    required property var cardArt
    required property bool upscaleClarity
    required property bool showFps
    property bool presentsMarks: true
    property Item mirroredAnnotations: null

    readonly property alias video: picture
    readonly property alias annotations: pictureMarks
    readonly property bool frameAvailable: picture.pictureSize.width > 0
    readonly property bool inspectionVisible: !!pictureMarks.inspectedCard
    readonly property int inspectionEnchantRows: pictureMarks.inspectedCard?.enchantments?.length || 0
    readonly property alias laserTrailVisible: pictureMarks.hasLocalTrail
    signal leaveRequested()
    signal boardArtRequested(var ids)
    signal frameStatusReported(bool available)

    function frameTime() {
        return frameSamples.pictureReady ? picture.submittedCaptureMs() : 0
    }
    title: "观战画面"
    flags: Qt.Window | Qt.FramelessWindowHint
    color: "#120c09"
    onClosing: event => {
        if (!viewerSurface.routeCloseToRoom)
            return
        event.accepted = false
        viewerSurface.leaveRequested()
    }

    // The embedded window can return at exactly the same bounds. Give Qt a
    // second chance after Win32 has finished showing it, without resetting OBS.
    Timer {
        id: resumePaint
        property double baseline: 0
        property int attempts: 0
        interval: 180
        repeat: true
        onTriggered: {
            if (!viewerSurface.visible || !viewerSurface.watching ||
                    picture.submittedFrames() !== baseline) {
                stop()
                return
            }
            picture.refreshPendingFrame()
            if (++attempts >= 4) stop()
        }
    }
    onVisibleChanged: {
        resumePaint.stop()
        if (visible && watching && objectName === "spectateViewerSurface") {
            resumePaint.baseline = picture.submittedFrames()
            resumePaint.attempts = 0
            resumePaint.restart()
        }
    }

    Timer {
        id: frameSamples

        property bool pictureReady: false
        property int fps: 0
        property real lastFrames: 0
        property real lastMarkFrames: 0
        property real lastSample: 0
        property real lastFrame: 0
        property bool hasPicture: false
        property bool stalled: false
        property int fpsSamples: 0

        running: viewerSurface.watching
        interval: 1000
        repeat: true
        onRunningChanged: {
            frameSamples.lastFrames = picture.submittedFrames()
            frameSamples.lastMarkFrames = frameSamples.lastFrames
            frameSamples.lastSample = Date.now()
            frameSamples.lastFrame = 0
            frameSamples.hasPicture = false
            frameSamples.pictureReady = false
            frameSamples.stalled = false
            frameSamples.fps = 0
            frameSamples.fpsSamples = 0
        }
        onTriggered: {
            const now = Date.now()
            const frames = picture.submittedFrames()
            const count = frames - frameSamples.lastFrames
            if (count > 0) {
                frameSamples.hasPicture = true
                frameSamples.lastFrame = now
            }
            if (count === 0 && viewerSurface.visible && picture.refreshPendingFrame() &&
                    !frameSamples.stalled)
                console.info("Spectate game-video pending repaint", viewerSurface.objectName)
            frameSamples.fps = Math.round(1000 * count / Math.max(1, now - frameSamples.lastSample))
            if (!viewerSurface.visible) frameSamples.lastFrame = now
            frameSamples.stalled = viewerSurface.visible && frameSamples.hasPicture && now - frameSamples.lastFrame > 2000
            frameSamples.pictureReady = frameSamples.hasPicture && !frameSamples.stalled && viewerSurface.frameAvailable
            frameSamples.lastFrames = frames
            frameSamples.lastSample = now
            if (++frameSamples.fpsSamples % 5 === 0)
                console.info("Spectate game-video submission FPS", frameSamples.fps,
                             picture.pictureSize.width, picture.pictureSize.height,
                             viewerSurface.visible ? "visible" : "hidden", viewerSurface.objectName)
            if (frameSamples.hasPicture || viewerSurface.frameAvailable)
                viewerSurface.frameStatusReported(viewerSurface.frameAvailable)
        }
    }

    Connections {
        target: viewerSurface.presentsMarks && viewerSurface.watching && viewerSurface.visible &&
            viewerSurface.marks.pending.length
            ? viewerSurface : null

        function onFrameSwapped() {
            const frames = picture.submittedFrames()
            if (frames === frameSamples.lastMarkFrames) return
            frameSamples.lastMarkFrames = frames
            viewerSurface.marks.renderMarks(picture.submittedCaptureMs())
        }
    }

    VideoView {
        id: picture
        anchors.fill: parent
        upscaleClarity: viewerSurface.upscaleClarity
    }
    HoverHandler {
        id: pictureHover
        enabled: viewerSurface.visible && !viewerSurface.drawing
        cursorShape: Qt.ArrowCursor
    }
    SpectateMarkLayer {
        id: pictureMarks
        anchors.fill: parent
        cardArt: viewerSurface.cardArt
        onRequestBoardArt: ids => viewerSurface.boardArtRequested(ids)
        marks: viewerSurface.marks
        mirroredAnnotations: viewerSurface.mirroredAnnotations
        frameNow: viewerSurface.frameTime
        drawing: viewerSurface.drawing
        canInspect: viewerSurface.inspectCards && pictureHover.hovered && viewerSurface.visible &&
            !pictureMarks.monsterBoardOpen
        canInspectMonster: viewerSurface.inspectCards && viewerSurface.visible
        inspectEnchants: viewerSurface.inspectEnchants
        enchantShortcutLabel: viewerSurface.enchantShortcutLabel
        cursor: pictureHover.point.position
        videoRect: {
            const size = picture.pictureSize
            if (size.width <= 0 || size.height <= 0) return Qt.rect(0, 0, 0, 0)
            const factor = Math.min(width / size.width, height / size.height)
            const w = size.width * factor, h = size.height * factor
            return Qt.rect((width - w) / 2, (height - h) / 2, w, h)
        }
    }
    Label {
        anchors.centerIn: parent
        visible: !viewerSurface.frameAvailable
        text: "等待房主画面…"
    }
    Label {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 32
        visible: viewerSurface.frameAvailable && frameSamples.stalled
        padding: 12
        color: "#ffe4be"
        background: Rectangle { color: "#ee211710"; radius: 4 }
        text: "等待房主画面恢复…"
    }
    Label {
        visible: viewerSurface.showFps
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.margins: 10
        padding: 7
        background: Rectangle { color: "#d9211710"; radius: 4 }
        text: !frameSamples.hasPicture ? "等待画面"
            : frameSamples.stalled ? "等待新画面"
            : frameSamples.fps + " FPS · 提交"
    }
}
