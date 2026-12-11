import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtCore
import Ratcast.Call
import Ratcast.Video

ApplicationWindow {
    id: window
    visible: true
    width: 400
    height: 720
    title: "Bazaar Spectate"
    color: watching ? "black" : "#111b1a"
    palette.text: "#e6efee"
    palette.windowText: "#e6efee"
    palette.placeholderText: "#9aaead"
    palette.highlight: "#3f7f70"

    required property var roomSession
    required property var call
    required property var actions
    property string code: ""
    property string token: ""
    property string annotationsUrl: ""
    property bool host: false
    property bool connecting: false
    property bool leaving: false
    property bool bound: false
    property bool full: false
    property bool autoGame: false
    property bool requestedPermissions: false
    property bool showCameras: false
    property bool watchMenuOpen: false
    property bool fillScreen: false
    property bool detailCapture: true
    property bool viewerSuspended: false
    property bool overlayAllowed: false
    readonly property bool gameOverlay: host && call.sharing && actions.screenAvailable && Qt.application.state !== Qt.ApplicationActive
    onGameOverlayChanged: {
        actions.updateOverlay(gameOverlay)
        if (gameOverlay) actions.displayMarks(JSON.stringify(hostMarks.visibleMarks))
    }
    onOverlayAllowedChanged: if (gameOverlay) actions.updateOverlay(true)
    onWatchingChanged: if (watching && !actions.screenAvailable) suspendViewer()
    property string message: ""
    property string backgroundReportText: ""
    property bool wasSharing: false
    property bool stoppingShare: false
    onHostChanged: actions.setHosting(host)
    readonly property bool watching: code.length > 0 && !host
    readonly property bool inRoom: bound && call.state === CallController.InRoom
    readonly property var captureRows: {
        const section = (call.stats || []).find(entry =>
            entry.rows.some(row => row.label === "Size") && entry.rows.some(row => row.label === "Encode"))
        return section?.rows || []
    }
    readonly property string notice: {
        if (!code || !call.notice) return ""
        if (call.notice.startsWith("The screen cannot be shared"))
            return "系统未能开始共享，请再点一次「开始共享」。"
        if (call.notice.startsWith("The camera is not allowed"))
            return "摄像头权限关闭，可在系统设置中开启。"
        if (call.notice.startsWith("There is no microphone") || call.notice.startsWith("The microphone cannot be used"))
            return "麦克风暂时无法使用，请检查录音权限和音频设备。"
        return call.notice
    }

    function openRoom(roomCode) {
        if (connecting || leaving || code) return
        message = ""
        connecting = true
        roomSession.open(roomCode)
    }

    function setFull(enabled) {
        if (full === enabled) return
        full = enabled
        if (enabled) showFullScreen()
        else showNormal()
        actions.setWide(enabled)
    }

    function leaveRoom(reason) {
        const active = !!code || connecting
        if (active) actions.markUi("退出房间")
        autoGame = false
        wasSharing = false
        switchToGame.stop()
        permissionDelay.stop()
        actions.onLeave()
        code = ""
        token = ""
        annotationsUrl = ""
        bound = false
        host = false
        connecting = false
        requestedPermissions = false
        roomActions.close()
        showCameras = false
        resumeViewer.stop()
        viewerSuspended = false
        watchTools.drawing = false
        setFull(false)
        if (active) {
            leaving = true
            roomSession.close()
        }
        if (call.state !== CallController.Idle) call.leave()
        call.muted = true
        call.camera = false
        message = reason || ""
    }

    function suspendViewer() {
        if (!watching) return
        actions.markUi("观战暂停显示")
        resumeViewer.stop()
        viewerSuspended = true
        if (watchMenuOpen) roomActions.close()
        watchTools.card = null
        watchTools.drawing = false
    }

    function resumeWatching() {
        if (watching && viewerSuspended && Qt.application.state === Qt.ApplicationActive) {
            resumeViewer.attempts = 0
            resumeViewer.restart()
        }
    }

    function annotationMemberName(peerId) {
        const member = call.embeddedMembers().find(entry => entry.id === peerId)
        return member?.name || ""
    }

    function openGame() {
        if (!actions.openGame())
            message = "请从桌面打开《The Bazaar》，或用最近任务切回游戏。"
    }

    function beginSharing() {
        if (!inRoom || call.choosing) return
        if (actions.captureStopping()) {
            message = "正在结束上次共享，请稍后再试。"
            return
        }
        message = ""
        autoGame = true
        actions.prepareHostMedia()
        actions.setCaptureQuality(detailCapture)
        call.shareSize = detailCapture ? "original" : "1080"
        call.shareFrameRate = 30
        call.share(true, false)
    }

    function stopSharing() {
        if (!host || !call.sharing || stoppingShare) return
        actions.markUi("停止共享")
        autoGame = false
        stoppingShare = true
        call.stopSharing()
        stoppingShare = false
    }

    onClosing: (event) => {
        if (!actions.quitting && host) {
            event.accepted = false
            actions.toBackground()
        } else if (!actions.quitting && full) {
            event.accepted = false
            setFull(false)
        } else {
            leaveRoom("")
        }
    }

    Binding {
        target: window.call
        property: "video"
        value: player
    }
    Binding {
        target: window.call
        property: "preview"
        value: ownCameraView
    }
    Binding on topPadding { when: window.watching; value: 0 }
    Binding on bottomPadding { when: window.watching; value: 0 }
    Binding on leftPadding { when: window.watching; value: 0 }
    Binding on rightPadding { when: window.watching; value: 0 }

    Settings {
        id: dockSettings
        category: "WatchPositions"
        property bool menuRight: false
        property real menuLevel: .12
        property bool laserRight: true
        property real laserLevel: .50
    }

    Component.onCompleted: {
        backgroundReportText = actions.backgroundReport()
        overlayAllowed = actions.overlayAllowed()
    }

    SpectateMarks {
        id: hostMarks
        objectName: "hostMarks"
        roomUrl: window.annotationsUrl
        token: window.token
        receiving: window.host && window.call.sharing
        hosting: true
        showOthers: true
        frameNow: () => window.call.annotationClock()
        memberName: window.annotationMemberName
        onVisibleMarksChanged: if (window.gameOverlay) window.actions.displayMarks(JSON.stringify(visibleMarks))
    }


    Connections {
        target: Qt.application
        function onStateChanged() {
            if (Qt.application.state === Qt.ApplicationActive)
                window.actions.markUi("Spectate 回到前台")
            if (Qt.application.state === Qt.ApplicationSuspended ||
                    Qt.application.state === Qt.ApplicationHidden)
                window.suspendViewer()
            if (Qt.application.state === Qt.ApplicationActive) {
                window.actions.refreshScreenAvailable()
                window.resumeWatching()
                window.backgroundReportText = window.actions.backgroundReport()
                window.overlayAllowed = window.actions.overlayAllowed()
            }
            if (Qt.application.state === Qt.ApplicationActive &&
                    window.inRoom && !window.requestedPermissions)
                permissionDelay.restart()
        }
    }

    Connections {
        target: window.actions
        function onStopSharingRequested() { window.stopSharing() }
        function onCloseRoomRequested() { window.leaveRoom("") }
        function onScreenAvailableChanged() {
            if (window.actions.screenAvailable) window.resumeWatching()
            else window.suspendViewer()
        }
        function onHostDetailChanged(cards, frame) {
            if (window.host && window.call.sharing && hostMarks.ready)
                hostMarks.sendCards({frame: frame > 0 ? frame : window.call.annotationClock(), cards})
        }
        function onHostStroke(points, point, id) {
            if (hostMarks.ready)
                hostMarks.sendMark(point ? "point" : "trail", window.call.annotationClock(), JSON.parse(points), id)
        }
        function onMicrophoneStartingChanged() { if (window.gameOverlay) window.actions.updateOverlay(true) }
        function onMicrophoneFailed(message) {
            window.message = message
            if (window.watching) roomActions.close()
        }
        function onMicrophoneDenied() {
            window.message = "麦克风权限关闭，可在系统设置中开启。"
        }
    }

    Connections {
        target: window.call
        function onStateChanged() {
            if (window.code && window.call.state === CallController.Idle)
                window.leaveRoom(window.notice || "媒体连接已结束，请重新加入。")
        }
        function onMutedChanged() { if (window.gameOverlay) window.actions.updateOverlay(true) }
        function onCameraChanged() { if (window.gameOverlay) window.actions.updateOverlay(true) }
        function onSharingChanged() {
            if (window.call.sharing) {
                window.wasSharing = true
                if (window.autoGame) {
                    window.autoGame = false
                    switchToGame.restart()
                }
            } else {
                if (window.wasSharing && window.host && !window.stoppingShare)
                    window.message = window.actions.shareEndedOnScreenOff()
                        ? "手机息屏后已结束共享。解锁后可重新开始共享。"
                        : "共享已中断。可以重新开始共享，或复制后台诊断。"
                window.wasSharing = false
            }
            window.backgroundReportText = window.actions.backgroundReport()
        }
        function onChoosingChanged() {
            if (window.call.choosing) return
            Qt.callLater(function() {
                if (!window.call.choosing && !window.call.sharing && window.autoGame) {
                    window.autoGame = false
                    if (!window.notice) window.message = "已结束授权，可重新开始共享。"
                }
                if (window.inRoom && !window.requestedPermissions && !window.call.sharing)
                    permissionDelay.restart()
            })
        }
    }

    Connections {
        target: window.roomSession
        function onRoomOpened(code, link, host, annotationsUrl, token) {
            if (!window.connecting) return
            window.connecting = false
            window.message = ""
            window.code = code
            window.host = host
            if (host) window.detailCapture = true
            window.annotationsUrl = annotationsUrl.toString()
            window.token = token
            window.call.deafened = false
            window.call.shareVolume = 1.0
            window.call.roomVoiceVolume = 1.0
            window.call.openSpectateRoom(link, host, true)
            const peer = window.call.spectatePeerId()
            if (window.call.state === CallController.Idle || !peer.length) {
                window.leaveRoom(window.notice || "无法建立媒体连接。")
                return
            }
            if (!host) window.setFull(true)
            window.roomSession.bindPeer(peer)
        }
        function onRequestFailed(message) {
            window.connecting = false
            window.message = message
        }
        function onPeersChanged(peers) {
            if (!window.code) return
            window.call.setSpectatePeers(peers)
            window.bound = true
            if (!window.requestedPermissions && !permissionDelay.running) {
                permissionDelay.restart()
            }
        }
        function onMembershipLost(message) {
            if (window.code) window.leaveRoom(message)
        }
        function onClosed() {
            window.leaving = false
        }
    }

    Timer {
        id: resumeViewer
        interval: 250
        property int attempts: 0
        onTriggered: {
            if (!window.watching || Qt.application.state !== Qt.ApplicationActive) return
            if (window.actions.screenAvailable) {
                window.actions.markUi("观战恢复显示")
                window.viewerSuspended = false
            } else if (++attempts < 16) {
                window.actions.refreshScreenAvailable()
                restart()
            }
        }
    }
    Timer {
        id: switchToGame
        interval: 320
        onTriggered: {
            if (window.host && window.call.sharing && Qt.application.state === Qt.ApplicationActive)
                window.openGame()
        }
    }
    Timer {
        id: permissionDelay
        interval: 550
        onTriggered: {
            if (window.inRoom && !window.call.choosing && !window.requestedPermissions &&
                    Qt.application.state === Qt.ApplicationActive) {
                window.requestedPermissions = true
                window.actions.requestRoomPermissions()
            }
        }
    }

    NicknameDialog {
        id: nicknameDialog
        parent: Overlay.overlay
        session: window.roomSession
    }

    ScrollView {
        id: lobby
        visible: !window.watching
        anchors.fill: parent
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        Item {
            width: lobby.availableWidth
            implicitHeight: lobbyContent.implicitHeight + 48

            ColumnLayout {
                id: lobbyContent
                width: Math.min(parent.width - 36, 470)
                anchors.horizontalCenter: parent.horizontalCenter
                y: 24
                spacing: 18

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    Rectangle {
                        Layout.preferredWidth: 46
                        Layout.preferredHeight: 46
                        radius: 13
                        color: "#263a35"
                        Image {
                            anchors.centerIn: parent
                            width: 31
                            height: 31
                            source: "qrc:/spectate/ratcast.png"
                            fillMode: Image.PreserveAspectFit
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        text: "Bazaar Spectate"
                        font.pixelSize: 22
                        font.weight: Font.Bold
                        color: "#f0f6f2"
                    }
                }

                Frame {
                    Layout.fillWidth: true
                    padding: 18
                    background: Rectangle {
                        radius: 22
                        color: "#1b2a27"
                        border.color: "#324440"
                    }
                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 12
                        Label {
                            text: window.host ? "共享游戏画面" : "加入观战"
                            font.pixelSize: 25
                            font.weight: Font.Bold
                            color: "#f0f6f2"
                        }
                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            color: "#a8bcb5"
                            text: !window.host ? "输入朋友发来的房间码。"
                                : window.call.sharing ? "返回游戏后继续传送画面，电脑可通过房间码观战。"
                                : window.call.choosing ? "请在安卓系统弹窗中确认共享。"
                                : "开始共享后，如果系统可以选择单个应用，请选择《The Bazaar》。"
                        }
                        TextField {
                            id: codeInput
                            visible: !window.host
                            Layout.fillWidth: true
                            Layout.preferredHeight: 51
                            placeholderText: "8 位房间码"
                            Accessible.name: "房间码"
                            maximumLength: 8
                            inputMethodHints: Qt.ImhPreferUppercase | Qt.ImhNoPredictiveText
                            font.pixelSize: 19
                            font.letterSpacing: 3
                            leftPadding: 14
                            background: Rectangle {
                                radius: 12
                                color: "#11201e"
                                border.color: codeInput.activeFocus ? "#9ce4cf" : "#415450"
                            }
                            onAccepted: if (joinButton.enabled) joinButton.clicked()
                        }
                        RowLayout {
                            visible: window.host
                            Layout.fillWidth: true
                            Label {
                                Layout.fillWidth: true
                                text: window.code
                                color: "#9ce4cf"
                                font.pixelSize: 24
                                font.letterSpacing: 2
                                font.bold: true
                            }
                            MobileButton {
                                compact: true
                                text: "复制房间码"
                                onClicked: {
                                    window.call.copy(window.code)
                                    window.message = "已复制房间码"
                                }
                            }
                        }
                        MobileButton {
                            id: joinButton
                            visible: !window.host
                            Layout.fillWidth: true
                            primary: true
                            text: window.connecting ? "正在连接…" : "加入房间"
                            enabled: !window.connecting && !window.leaving
                                     && /^[23456789ABCDEFGHJKLMNPQRSTUVWXYZ]{8}$/.test(codeInput.text.toUpperCase())
                            onClicked: {
                                Qt.inputMethod.hide()
                                codeInput.focus = false
                                window.openRoom(codeInput.text)
                            }
                        }
                        MobileButton {
                            visible: window.host
                            Layout.fillWidth: true
                            enabled: window.inRoom && !window.call.choosing
                            primary: true
                            text: window.call.sharing ? "返回游戏" : window.call.choosing
                                                        ? "等待系统授权…" : "开始共享"
                            onClicked: {
                                if (window.call.sharing) window.openGame()
                                else window.beginSharing()
                            }
                        }
                        MobileButton {
                            visible: window.host && window.call.sharing
                            Layout.fillWidth: true
                            text: "停止共享"
                            onClicked: window.stopSharing()
                        }
                        MobileButton {
                            visible: window.host && !window.call.sharing && !window.call.choosing
                            Layout.fillWidth: true
                            text: "去游戏"
                            onClicked: window.openGame()
                        }
                        MobileButton {
                            visible: window.host
                            Layout.fillWidth: true
                            destructive: true
                            text: "关闭房间"
                            onClicked: window.leaveRoom("")
                        }
                    }
                }

                Frame {
                    objectName: "runGameBeforeHosting"
                    visible: !window.host
                    Layout.fillWidth: true
                    padding: 12
                    background: Rectangle {
                        color: "#203a34"
                        border.color: "#569781"
                        radius: 12
                    }
                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 8
                        Label {
                            Layout.fillWidth: true
                            text: "请先打开《The Bazaar》并进入游戏，再打开 Spectate 创建房间。"
                            color: "#d5f6e9"
                            font.pixelSize: 16
                            font.bold: true
                            wrapMode: Text.Wrap
                        }
                        MobileButton {
                            text: "打开游戏"
                            compact: true
                            onClicked: window.openGame()
                        }
                    }
                }

                MobileButton {
                    visible: !window.host
                    Layout.fillWidth: true
                    text: "创建房间"
                    enabled: !window.connecting && !window.leaving
                    onClicked: window.openRoom("")
                }

                MobileButton {
                    visible: window.host && !window.overlayAllowed
                    Layout.fillWidth: true
                    text: "允许游戏内悬浮控件"
                    onClicked: window.actions.requestOverlay()
                }

                MobileButton {
                    Layout.fillWidth: true
                    text: window.call.name ? "我的昵称 · " + window.call.name : "设置昵称"
                    onClicked: nicknameDialog.edit(window.call.name)
                }

                RowLayout {
                    objectName: "hostQualityAndDiagnostics"
                    visible: window.host || window.backgroundReportText.length > 0
                    Layout.fillWidth: true
                    spacing: 5
                    MobileButton {
                        visible: window.host
                        compact: true
                        selected: !window.detailCapture
                        enabled: !window.call.sharing && !window.call.choosing
                        text: "标准"
                        onClicked: window.detailCapture = false
                    }
                    MobileButton {
                        visible: window.host
                        compact: true
                        selected: window.detailCapture
                        enabled: !window.call.sharing && !window.call.choosing
                        text: "高清"
                        onClicked: window.detailCapture = true
                    }
                    MobileButton {
                        visible: window.host
                        compact: true
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        enabled: window.captureRows.length > 0
                        text: "画面诊断"
                        Accessible.name: "复制画面诊断"
                        onClicked: {
                            const names = {"Size": "输出尺寸", "Encoder": "编码器", "Frame rate": "发送与采集帧率",
                                "Bitrate": "码率", "Encode": "编码耗时", "Skipped, keyframes, dropped": "跳帧、关键帧、丢帧"}
                            window.call.copy(window.captureRows.filter(row => names[row.label])
                                .map(row => names[row.label] + "  " + row.value).join("\n"))
                            window.message = "已复制画面诊断"
                        }
                    }
                    MobileButton {
                        compact: true
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        enabled: window.backgroundReportText.length > 0
                        text: window.host ? "后台诊断" : "复制后台诊断"
                        Accessible.name: "复制后台诊断"
                        onClicked: {
                            window.backgroundReportText = window.actions.backgroundReport()
                            window.call.copy(window.backgroundReportText)
                            window.message = "已复制后台诊断"
                        }
                    }
                }

                Label {
                    visible: text.length > 0
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: "#c3d3cd"
                    text: window.leaving ? "正在离开房间…" : window.message || window.notice
                }
            }
        }
    }

    Item {
        id: theater
        visible: window.watching
        anchors.fill: parent
        clip: true
        readonly property var margins: SafeArea.margins
        readonly property bool covering: window.full && window.fillScreen
        readonly property real fitScale: player.pictureSize.width > 0 && player.pictureSize.height > 0
            ? Math.min(width / player.pictureSize.width, height / player.pictureSize.height) : 0
        readonly property real coverScale: covering && fitScale > 0
            ? Math.max(width / player.pictureSize.width, height / player.pictureSize.height) : fitScale
        readonly property real zoom: fitScale > 0 ? coverScale / fitScale : 1
        readonly property real pictureWidth: player.pictureSize.width * coverScale
        readonly property real pictureHeight: player.pictureSize.height * coverScale
        readonly property rect picture: Qt.rect((width - pictureWidth) / 2, (height - pictureHeight) / 2,
                                                pictureWidth, pictureHeight)

        VideoView {
            id: player
            objectName: "watchVideo"
            anchors.fill: parent
            visible: !window.viewerSuspended
            // Keep the video item's geometry and attachment stable during fit/crop changes.
            transformOrigin: Item.Center
            scale: theater.zoom
        }
        Label {
            anchors.centerIn: parent
            visible: player.pictureSize.width <= 0
            text: window.viewerSuspended ? "正在恢复画面…" :
                window.bound ? "等待房主共享画面…" : "正在连接房间…"
            color: "#c3d3cd"
        }
        WatchTools {
            id: watchTools
            anchors.fill: parent
            picture: theater.picture
            video: player
            memberName: window.annotationMemberName
            annotationsUrl: window.annotationsUrl
            token: window.token
        }

        DockedTool {
            id: menuButton
            objectName: "watchMenuButton"
            margins: theater.margins
            rightEdge: dockSettings.menuRight
            level: dockSettings.menuLevel
            symbol: "menu"
            label: window.watchMenuOpen ? "收起房间控件" : "展开房间控件"
            selected: window.watchMenuOpen
            onActivated: roomActions.open()
            onDocked: (right, level) => {
                dockSettings.menuRight = right
                dockSettings.menuLevel = level
            }
        }

        RoomActionSheet {
            id: roomActions
            parent: Overlay.overlay
            code: window.code
            nickname: window.call.name
            audioAvailable: window.actions.audioAvailable
            microphoneStarting: window.actions.microphoneStarting
            muted: window.call.muted
            camera: window.call.camera
            camerasAvailable: window.call.cameras > 0 || window.call.camera
            showCameras: window.showCameras
            fillScreen: window.fillScreen
            full: window.full
            inRoom: window.inRoom
            onOpened: window.watchMenuOpen = true
            onClosed: window.watchMenuOpen = false
            onCopyCode: {
                window.call.copy(window.code)
                close()
                window.message = "已复制房间码"
            }
            onEditNickname: { close(); nicknameDialog.edit(window.call.name) }
            onToggleMic: window.actions.toggleMicrophone()
            onToggleCamera: window.actions.toggleCamera()
            onToggleCameras: window.showCameras = !window.showCameras
            onToggleFit: window.fillScreen = !window.fillScreen
            onEnterFullScreen: { close(); window.setFull(true) }
            onLeaveRoom: window.leaveRoom("")
        }

        Row {
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.topMargin: theater.margins.top + 8
            anchors.rightMargin: theater.margins.right + 8
            spacing: 6
            visible: window.showCameras
            Rectangle {
                visible: window.call.camera
                width: Math.min(114, theater.width / 4)
                height: width * 0.69
                radius: 8
                color: "#182522"
                border.color: "#4f6961"
                clip: true
                VideoView {
                    id: ownCameraView
                    anchors.fill: parent
                    anchors.margins: 1
                }
            }
            Repeater {
                model: window.call.members
                delegate: Rectangle {
                    id: guestCamera
                    required property string peerId
                    required property bool cameraShown
                    visible: cameraShown
                    width: Math.min(114, theater.width / 4)
                    height: width * 0.69
                    color: "#182522"
                    border.color: "#4f6961"
                    radius: 8
                    clip: true
                    Component.onCompleted: window.call.setCameraView(peerId, cameraVideo)
                    Component.onDestruction: window.call.setCameraView(peerId, null)
                    VideoView {
                        id: cameraVideo
                        anchors.fill: parent
                        anchors.margins: 1
                    }
                }
            }
        }

        MobileCard {
            id: detail
            parent: theater
            card: watchTools.card
            onDismissed: watchTools.card = null
        }

        DockedTool {
            id: laserButton
            objectName: "laserButton"
            margins: theater.margins
            rightEdge: dockSettings.laserRight
            level: dockSettings.laserLevel
            symbol: "laser"
            label: watchTools.drawing ? "关闭激光笔" : "开启激光笔"
            selected: watchTools.drawing
            onActivated: {
                if (!watchTools.ready) return
                roomActions.close()
                watchTools.drawing = !watchTools.drawing
            }
            onDocked: (right, level) => {
                dockSettings.laserRight = right
                dockSettings.laserLevel = level
            }
        }

        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: theater.margins.bottom + 12
            width: Math.min(420, parent.width - 24)
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            color: "#edf8f1"
            style: Text.Outline
            styleColor: "#13201d"
            text: window.message || window.notice
            visible: text.length > 0
        }
    }
}
