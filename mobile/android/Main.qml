import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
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
    property bool showCameras: true
    property string message: ""
    readonly property bool watching: code.length > 0 && !host
    readonly property bool inRoom: bound && call.state === CallController.InRoom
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
        autoGame = false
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

    function openGame() {
        if (!actions.openGame())
            message = "请从桌面打开《The Bazaar》，或用最近任务切回游戏。"
    }

    function beginSharing() {
        if (!inRoom || call.choosing) return
        message = ""
        autoGame = true
        call.shareSize = "720"
        call.shareFrameRate = 30
        call.share(true, false)
    }

    onClosing: (event) => {
        if (full) {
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

    Connections {
        target: Qt.application
        function onStateChanged() {
            if (Qt.application.state === Qt.ApplicationActive &&
                    window.inRoom && !window.requestedPermissions)
                permissionDelay.restart()
        }
    }

    Connections {
        target: window.actions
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
        function onSharingChanged() {
            if (!window.call.sharing || !window.autoGame) return
            window.autoGame = false
            switchToGame.restart()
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
            window.annotationsUrl = annotationsUrl.toString()
            window.token = token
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
                    MobileButton {
                        visible: window.host
                        compact: true
                        text: "关房"
                        onClicked: window.leaveRoom("")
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
                                : window.call.sharing ? "正在共享，电脑端可通过房间码观看。"
                                : window.call.choosing ? "请在安卓系统弹窗中确认共享。"
                                : "开始共享后，在系统弹窗里选择《The Bazaar》。"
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
                            onClicked: {
                                window.autoGame = false
                                window.call.stopSharing()
                            }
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

                RowLayout {
                    visible: window.host
                    Layout.fillWidth: true
                    MobileButton {
                        visible: window.actions.audioAvailable
                        text: window.call.muted ? "开麦" : "关麦"
                        enabled: window.inRoom
                        onClicked: window.actions.toggleMicrophone()
                    }
                    MobileButton {
                        text: window.call.camera ? "关闭摄像头" : "打开摄像头"
                        enabled: window.inRoom
                        onClicked: window.call.camera = !window.call.camera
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
        readonly property real pictureScale: player.pictureSize.width > 0 && player.pictureSize.height > 0
            ? Math.min(width / player.pictureSize.width, height / player.pictureSize.height) : 0
        readonly property real pictureWidth: player.pictureSize.width * pictureScale
        readonly property real pictureHeight: player.pictureSize.height * pictureScale

        VideoView {
            id: player
            objectName: "watchVideo"
            anchors.fill: parent
        }
        Label {
            anchors.centerIn: parent
            visible: player.pictureSize.width <= 0
            text: window.bound ? "等待房主共享画面…" : "正在连接房间…"
            color: "#c3d3cd"
        }
        WatchTools {
            id: watchTools
            anchors.fill: parent
            picture: Qt.rect((theater.width - theater.pictureWidth) / 2,
                             (theater.height - theater.pictureHeight) / 2,
                             theater.pictureWidth, theater.pictureHeight)
            video: player
            annotationsUrl: window.annotationsUrl
            token: window.token
            onEmptyCard: {
                window.message = "这个位置暂无物品信息"
                clearHint.restart()
            }
        }

        Rectangle {
            id: watchBar
            objectName: "watchBar"
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: 46
            color: "#df11221f"
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                spacing: 6
                MobileButton {
                    compact: true
                    text: "退出"
                    onClicked: window.leaveRoom("")
                }
                Label {
                    Layout.fillWidth: true
                    text: window.code
                    color: "#dcece5"
                    font.pixelSize: 14
                    font.letterSpacing: 1
                }
                MobileButton {
                    compact: true
                    text: window.full ? "竖屏" : "全屏"
                    onClicked: window.setFull(!window.full)
                }
            }
        }

        Row {
            anchors.top: watchBar.bottom
            anchors.right: parent.right
            anchors.margins: 8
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

        Frame {
            id: detail
            visible: watchTools.card !== null
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: toolsBar.top
            anchors.bottomMargin: 10
            width: Math.min(parent.width - 26, 480)
            padding: 12
            background: Rectangle {
                color: "#ef182925"
                border.color: "#57786d"
                radius: 12
            }
            ColumnLayout {
                anchors.fill: parent
                spacing: 6
                RowLayout {
                    Layout.fillWidth: true
                    Label {
                        Layout.fillWidth: true
                        text: watchTools.card?.name || ""
                        font.bold: true
                        color: "#e9f8f0"
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                    }
                    MobileButton {
                        compact: true
                        text: "关闭"
                        onClicked: watchTools.card = null
                    }
                }
                ScrollView {
                    id: detailScroll
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(detailText.implicitHeight, theater.height * .27)
                    contentWidth: availableWidth
                    Label {
                        id: detailText
                        width: detailScroll.availableWidth
                        wrapMode: Text.Wrap
                        color: "#d1e0d7"
                        textFormat: Text.PlainText
                        text: {
                            const card = watchTools.card
                            if (!card) return ""
                            const header = [card.cooldown ? "冷却 " + card.cooldown + " 秒" : "",
                                            card.details || ""].filter(Boolean)
                            const lineup = (card.lineup || []).map(item => item.name
                                           + (item.details ? "  " + item.details : ""))
                            return header.concat(lineup).join("\n")
                        }
                    }
                }
            }
        }

        Row {
            id: toolsBar
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 8
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 6
            MobileButton {
                compact: true
                text: "激光笔"
                selected: watchTools.drawing
                enabled: watchTools.ready
                onClicked: watchTools.drawing = !watchTools.drawing
            }
            MobileButton {
                compact: true
                visible: window.actions.audioAvailable
                text: window.call.muted ? "开麦" : "关麦"
                onClicked: window.actions.toggleMicrophone()
            }
            MobileButton {
                compact: true
                text: window.call.camera ? "关摄像头" : "开摄像头"
                onClicked: window.call.camera = !window.call.camera
            }
            MobileButton {
                compact: true
                visible: window.call.cameras > 0 || window.call.camera
                text: window.showCameras ? "隐藏成员" : "显示成员"
                onClicked: window.showCameras = !window.showCameras
            }
        }

        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: detail.visible ? detail.top : toolsBar.top
            anchors.bottomMargin: 6
            width: Math.min(420, parent.width - 24)
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            color: "#edf8f1"
            style: Text.Outline
            styleColor: "#13201d"
            text: window.message || window.notice
            visible: text.length > 0
        }
        Timer {
            id: clearHint
            interval: 1800
            onTriggered: if (window.message === "这个位置暂无物品信息") window.message = ""
        }
    }
}
