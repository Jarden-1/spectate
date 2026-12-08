import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Controls.impl
import QtQuick.Layouts
import Ratcast.Call
import Ratcast.Video
import "../controls"

Window {
    id: speakerDock
    objectName: "spectateSpeakerDock"
    required property CallController call
    required property bool joined
    required property bool available
    required property bool controlsVisible
    required property bool pointerInside
    required property bool motionEnabled
    required property bool mirrorSelf
    required property size placementArea
    required property int gameWidth
    required property color gameField
    required property color gameGold
    required property var speakerNames
    required property point savedPosition
    readonly property alias preview: dockSelf

    signal positionRequested(point next)
    signal placementChanged
    signal membersRefreshRequested

    component DockIcon: SpectateRoomIcon { motionEnabled: speakerDock.motionEnabled }
    component DockGrip: SpectatePanelGrip {
        placementArea: speakerDock.placementArea
        motionEnabled: speakerDock.motionEnabled
        revealed: speakerDock.pointerInside
        dockPoint: speakerDock.dockPoint
        panelWindow: speakerDock
        onMoved: next => speakerDock.positionRequested(next)
    }

    property string mode: "tab"
    property string cameraPeer: ""
    property string cameraName: ""
    property string selectedPeer: ""
    property bool selfPinned: false
    property bool namesExpanded: false
    property bool keyboardInUse: false
    property point dockPoint: speakerDock.savedPosition
    readonly property bool onRight: speakerDock.savedPosition.x >= .5
    Behavior on dockPoint {
        enabled: speakerDock.motionEnabled && !speakerDock.dragging
        PropertyAnimation { duration: 155; easing.type: Easing.OutCubic }
    }
    readonly property bool dragging: compactDockGrip.pressed || expandedDockGrip.pressed || cameraGrip.pressed
    onDockPointChanged: speakerDock.placementChanged()
    property real cameraWidth: 264
    property int remoteFrames: 0
    property real remoteLastFrame: 0
    readonly property bool showingCamera: visible && mode === "camera"
    readonly property bool showingSelf: selfPinned || !cameraPeer
    readonly property bool localFrameAvailable: dockSelf.pictureSize.width > 0
    readonly property bool remoteFrameAvailable: dockRemote.pictureSize.width > 0
    readonly property bool toolsVisible: mode !== "tab" && (speakerDock.pointerInside || (keyboardInUse && active))
    readonly property real cameraDisplayWidth: Math.min(speakerDock.gameWidth, cameraWidth)
    property var activeNames: call.speaking && !call.muted
        ? ["你"].concat(speakerDock.speakerNames) : speakerDock.speakerNames
    flags: Qt.Tool | Qt.FramelessWindowHint
    visible: speakerDock.controlsVisible && speakerDock.available
    width: mode === "tab" ? 56 : mode === "camera" ? cameraDisplayWidth : Math.min(speakerDock.gameWidth, 254)
    height: mode === "tab" ? 40 : (showingCamera ? 42 + Math.round(cameraDisplayWidth * 9 / 16)
        : 42) + (namesExpanded && !showingCamera ? 96 : 0)
    onWidthChanged: speakerDock.placementChanged()
    onActiveChanged: if (!active) keyboardInUse = false
    color: "transparent"
    Material.theme: Material.Dark
    Material.accent: "#d5a355"
    Material.foreground: "#f4dec1"
    title: "观战通话"
    function focusMicrophone() {
        const control = showingCamera ? cameraMic : dockMic
        control.forceActiveFocus(Qt.ShortcutFocusReason)
    }

    function cameraChanged(enabled) {
        if (enabled && controlsVisible && available) {
            selfPinned = true
            mode = "camera"
            selfPreviewTimer.restart()
        } else if (!enabled) {
            selfPinned = false
            selfPreviewTimer.stop()
            dockSelf.clear()
        }
    }

    function reset() {
        fold()
        cameraPeer = ""
        cameraName = ""
        selfPinned = false
        selfPreviewTimer.stop()
        namesExpanded = false
        cameraSwitch.stop()
    }

    function updateCamera(peer, name, delay) {
        if (delay) {
            if (!cameraSwitch.running || cameraSwitch.peer !== peer) {
                cameraSwitch.peer = peer
                cameraSwitch.name = name
                cameraSwitch.restart()
            }
        } else {
            cameraSwitch.stop()
            cameraPeer = peer
            cameraName = name
        }
    }

    function resizeCamera(next) {
        cameraWidth = Math.max(Math.min(184, speakerDock.gameWidth), Math.min(460, speakerDock.gameWidth, next))
    }
    function fold() {
        namesExpanded = false
        selectedPeer = ""
        mode = "tab"
        if (speakerDock.joined) speakerDock.membersRefreshRequested()
    }
    function selectCamera(peer, name) {
        cameraSwitch.stop()
        selfPreviewTimer.stop()
        selectedPeer = peer
        cameraPeer = peer
        cameraName = name
        selfPinned = false
        mode = "camera"
    }

    Timer {
        id: cameraSwitch
        interval: 750
        property string peer
        property string name
        onTriggered: {
            speakerDock.cameraPeer = peer
            speakerDock.cameraName = name
            if (speakerDock.joined) speakerDock.membersRefreshRequested()
        }
    }
    Timer {
        id: selfPreviewTimer
        interval: 5000
        onTriggered: speakerDock.selfPinned = false
    }

    SpectatePlate {
        motionEnabled: speakerDock.motionEnabled
        anchors.fill: parent
        corner: 8
        flushRight: speakerDock.dockPoint.x === 1
        flushLeft: speakerDock.dockPoint.x === 0
        flushTop: speakerDock.dockPoint.y === 0
        flushBottom: speakerDock.dockPoint.y === 1
    }
    Timer {
        interval: 500
        repeat: true
        running: speakerDock.showingCamera && !speakerDock.showingSelf
        onTriggered: {
            const frames = dockRemote.submittedFrames()
            if (frames !== speakerDock.remoteFrames) {
                speakerDock.remoteFrames = frames
                speakerDock.remoteLastFrame = Date.now()
            }
            dockStatus.stale = Date.now() - speakerDock.remoteLastFrame > 5000
        }
    }
    RowLayout {
        anchors.fill: parent
        spacing: 0
        layoutDirection: speakerDock.onRight ? Qt.RightToLeft : Qt.LeftToRight
        visible: speakerDock.mode === "tab"
        DockGrip {
            id: compactDockGrip
            Layout.preferredWidth: 20
            Layout.fillHeight: true
        }
        DockIcon {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.fillHeight: true
            compactIcon: true
            glyph: "chevron"
            glyphRotation: speakerDock.onRight ? 90 : -90
            text: "打开通话面板"
            onClicked: speakerDock.mode = "summary"
        }
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 1
        spacing: 0
        clip: true
        visible: speakerDock.mode !== "tab"
        RowLayout {
            Layout.fillWidth: true
            spacing: 0
            Layout.leftMargin: 2
            Layout.rightMargin: 2
            DockGrip {
                id: expandedDockGrip
            }
            DockIcon {
                id: dockMic
                visible: !speakerDock.showingCamera
                glyph: call.muted ? "mic-off" : "mic"
                text: call.muted ? "打开麦克风" : "关闭麦克风"
                compactIcon: true
                selected: !call.muted && call.speaking
                microphoneLevel: call.muted ? 0 : call.microphoneLevel
                onClicked: call.muted = !call.muted
            }
            Label {
                Layout.fillWidth: true
                elide: Text.ElideRight
                textFormat: Text.PlainText
                color: speakerDock.activeNames.length ? "#ffe1a2" : "#d4b99c"
                text: speakerDock.activeNames.length
                    ? "正在说话 · " + speakerDock.activeNames[0] : "暂无发言"
            }
            DockIcon {
                visible: !speakerDock.showingCamera && (speakerDock.activeNames.length > 1 || speakerDock.namesExpanded)
                glyph: "users"
                text: "发言者（" + speakerDock.activeNames.length + "）"
                compactIcon: true
                selected: speakerDock.namesExpanded
                onClicked: speakerDock.namesExpanded = !speakerDock.namesExpanded
            }
            DockIcon {
                glyph: speakerDock.showingCamera ? "minimize" : "maximize"
                text: speakerDock.showingCamera ? "仅显示发言" : "展开摄像头画面"
                compactIcon: true
                onClicked: speakerDock.mode = speakerDock.showingCamera ? "summary" : "camera"
            }
            DockIcon {
                glyph: "chevron"
                glyphRotation: speakerDock.onRight ? -90 : 90
                text: "收起通话面板"
                compactIcon: true
                onClicked: speakerDock.fold()
            }
        }
        ListView {
            visible: speakerDock.namesExpanded && !speakerDock.showingCamera
            Layout.fillWidth: true
            Layout.preferredHeight: 96
            Layout.leftMargin: 9
            clip: true
            model: speakerDock.activeNames
            delegate: Label {
                required property string modelData
                width: ListView.view.width
                text: modelData
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
            }
            ScrollBar.vertical: ScrollBar {}
        }
        Rectangle {
            visible: speakerDock.showingCamera
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: speakerDock.gameField
            clip: true
            VideoView {
                id: dockSelf
                anchors.fill: parent
                visible: speakerDock.showingSelf && call.camera
                transform: Scale {
                    origin.x: dockSelf.width / 2
                    xScale: speakerDock.mirrorSelf ? -1 : 1
                }
            }
            VideoView {
                id: dockRemote
                anchors.fill: parent
                visible: !speakerDock.showingSelf
                property string attachedPeer: ""
                readonly property string targetPeer: speakerDock.joined && speakerDock.available ? speakerDock.cameraPeer : ""
                onTargetPeerChanged: {
                    if (attachedPeer)
                        call.setCameraView(attachedPeer, null)
                    clear()
                    speakerDock.remoteLastFrame = Date.now()
                    speakerDock.remoteFrames = submittedFrames()
                    dockStatus.stale = false
                    attachedPeer = targetPeer
                    if (attachedPeer)
                        call.setCameraView(attachedPeer, dockRemote)
                }
            }
            Label {
                id: dockStatus
                property bool stale: false
                anchors.centerIn: parent
                anchors.verticalCenterOffset: speakerDock.showingSelf && !call.camera ? 13 : 0
                visible: speakerDock.showingSelf ? !speakerDock.localFrameAvailable
                    : !speakerDock.remoteFrameAvailable || stale
                padding: 6
                color: "#d4b99c"
                background: Rectangle { radius: 5; color: "#e6271b14" }
                text: speakerDock.showingSelf ? (call.camera ? "正在开启摄像头…" : "暂无摄像头画面")
                    : stale ? (speakerDock.remoteFrameAvailable ? "摄像头画面停滞" : "摄像头暂无画面")
                    : "正在连接摄像头…"
            }
            IconImage {
                visible: speakerDock.showingSelf && !call.camera
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: dockStatus.top
                anchors.bottomMargin: 5
                width: 25
                height: 25
                source: Qt.resolvedUrl("../../icons/video-off.svg")
                color: speakerDock.gameGold
            }
            Label {
                readonly property size frame: dockRemote.pictureSize
                readonly property real scaleToFit: frame.width > 0 && frame.height > 0
                    ? Math.min(parent.width / frame.width, parent.height / frame.height) : 0
                readonly property real pictureWidth: scaleToFit > 0 ? frame.width * scaleToFit : parent.width
                readonly property real pictureHeight: scaleToFit > 0 ? frame.height * scaleToFit : parent.height
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.rightMargin: (parent.width - pictureWidth) / 2 + 6
                anchors.topMargin: (parent.height - pictureHeight) / 2 + 6
                width: Math.max(0, Math.min(implicitWidth, pictureWidth - 12))
                visible: !speakerDock.showingSelf && !!speakerDock.cameraPeer
                padding: 4
                elide: Text.ElideRight
                textFormat: Text.PlainText
                text: speakerDock.cameraName
                background: Rectangle { radius: 4; color: "#e6271b14" }
            }
            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 40
                opacity: speakerDock.toolsVisible ? 1 : 0
                visible: opacity > 0
                color: "#ed241710"
                Behavior on opacity {
                    enabled: speakerDock.motionEnabled
                    NumberAnimation { duration: 115; easing.type: Easing.OutQuad }
                }
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 27
                    anchors.rightMargin: 3
                    spacing: 0
                    DockIcon {
                        id: cameraMic
                        glyph: call.muted ? "mic-off" : "mic"
                        text: call.muted ? "打开麦克风" : "关闭麦克风"
                        compactIcon: true
                        microphoneLevel: call.muted ? 0 : call.microphoneLevel
                        onClicked: call.muted = !call.muted
                    }
                    DockIcon {
                        glyph: call.camera ? "video" : "video-off"
                        text: call.camera ? "关闭摄像头" : "打开摄像头"
                        compactIcon: true
                        onClicked: {
                            call.camera = !call.camera
                            speakerDock.selfPinned = call.camera
                            if (call.camera) selfPreviewTimer.restart()
                        }
                    }
                    DockIcon {
                        visible: call.camera && !!speakerDock.cameraPeer
                        glyph: "user"
                        text: speakerDock.selfPinned ? "切回对方画面" : "看自己的摄像头"
                        compactIcon: true
                        selected: speakerDock.selfPinned
                        onClicked: {
                            selfPreviewTimer.stop()
                            speakerDock.selfPinned = !speakerDock.selfPinned
                        }
                    }
                    Item { Layout.fillWidth: true }
                }
            }
            MouseArea {
                id: cameraGrip
                anchors.left: speakerDock.onRight ? parent.left : undefined
                anchors.right: speakerDock.onRight ? undefined : parent.right
                anchors.bottom: parent.bottom
                width: 26
                height: 26
                hoverEnabled: true
                enabled: speakerDock.showingCamera
                opacity: speakerDock.toolsVisible || pressed ? 1 : 0
                cursorShape: speakerDock.onRight ? Qt.SizeBDiagCursor : Qt.SizeFDiagCursor
                preventStealing: true
                property point startPointer
                property real startWidth
                onPressed: mouse => {
                    startPointer = mapToGlobal(mouse.x, mouse.y)
                    startWidth = speakerDock.cameraDisplayWidth
                }
                onPositionChanged: mouse => {
                    if (!pressed) return
                    const current = mapToGlobal(mouse.x, mouse.y)
                    const dx = (startPointer.x - current.x) * (speakerDock.onRight ? 1 : -1)
                    const dy = (current.y - startPointer.y) * 16 / 9
                    speakerDock.resizeCamera(startWidth + (Math.abs(dx) > Math.abs(dy) ? dx : dy))
                }
                IconImage {
                    anchors.centerIn: parent
                    width: 18
                    height: 18
                    source: Qt.resolvedUrl("../../icons/resize-diagonal.svg")
                    mirror: speakerDock.onRight
                    color: cameraGrip.containsMouse || cameraGrip.pressed ? "#fff2bc" : speakerDock.gameGold
                }
            }
        }
    }
}
