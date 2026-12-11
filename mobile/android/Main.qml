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
    color: "#11141a"
    palette.windowText: "#f1f3f5"
    palette.text: "#f1f3f5"
    palette.base: "#262d38"
    palette.button: "#253142"
    palette.buttonText: "#f1f3f5"
    palette.highlight: "#277a77"
    palette.highlightedText: "white"
    palette.placeholderText: "#a7b2c3"

    required property var roomSession
    property string code: ""
    property bool host: false
    property bool connecting: false
    property bool leaving: false
    property bool bound: false
    property string message: ""

    function openRoom(roomCode) {
        if (connecting || leaving || code.length > 0) return
        message = ""
        connecting = true
        roomSession.open(roomCode)
    }

    function leaveRoom(reason) {
        const active = code.length > 0 || connecting
        code = ""
        bound = false
        host = false
        connecting = false
        if (active) {
            leaving = true
            roomSession.close()
        }
        if (call.state !== CallController.Idle) call.leave()
        message = reason || ""
    }

    onClosing: leaveRoom("")

    CallController {
        id: call
        gameCompanion: true
        muted: true
        video: player
        onStateChanged: {
            if (window.code.length > 0 && state === CallController.Idle)
                window.leaveRoom(notice || "媒体连接已结束，请重新加入。")
        }
    }

    Connections {
        target: window.roomSession
        function onRoomOpened(code, link, host) {
            if (!window.connecting) return
            window.connecting = false
            window.code = code
            window.host = host
            call.openSpectateRoom(link, host, true)
            const peer = call.spectatePeerId()
            if (call.state === CallController.Idle || !peer.length) {
                window.leaveRoom(call.notice || "无法建立媒体连接。")
                return
            }
            window.roomSession.bindPeer(peer)
        }
        function onRequestFailed(message) {
            window.connecting = false
            window.message = message
        }
        function onPeersChanged(peers) {
            if (!window.code.length) return
            call.setSpectatePeers(peers)
            window.bound = true
        }
        function onMembershipLost(message) {
            if (window.code.length) window.leaveRoom(message)
        }
        function onClosed() {
            window.leaving = false
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 12

        Label {
            text: window.code ? (window.host ? "共享游戏" : "观战") : "Bazaar Spectate"
            font.pixelSize: 23
            font.bold: true
        }

        ColumnLayout {
            visible: window.code.length === 0
            Layout.fillWidth: true
            spacing: 12

            TextField {
                id: codeInput
                Layout.fillWidth: true
                Layout.preferredHeight: 52
                placeholderText: "输入 8 位房间码"
                Accessible.name: "房间码"
                maximumLength: 8
                inputMethodHints: Qt.ImhPreferUppercase | Qt.ImhNoPredictiveText
                onAccepted: if (joinButton.enabled) joinButton.clicked()
            }
            Button {
                id: joinButton
                Layout.fillWidth: true
                Layout.preferredHeight: 48
                text: "加入房间"
                enabled: !window.connecting && !window.leaving
                         && /^[23456789ABCDEFGHJKLMNPQRSTUVWXYZ]{8}$/.test(codeInput.text.toUpperCase())
                onClicked: {
                    Qt.inputMethod.hide()
                    codeInput.focus = false
                    window.openRoom(codeInput.text)
                }
            }
            Button {
                Layout.fillWidth: true
                Layout.preferredHeight: 48
                text: "创建房间"
                enabled: !window.connecting && !window.leaving
                onClicked: window.openRoom("")
            }
        }

        RowLayout {
            visible: window.code.length > 0
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                text: "房间码  " + window.code
                font.pixelSize: 17
            }
            Button {
                text: "复制"
                Layout.minimumHeight: 44
                onClicked: call.copy(window.code)
            }
            Button {
                text: window.host ? "关房" : "退出"
                Layout.minimumHeight: 44
                onClicked: window.leaveRoom("")
            }
        }

        Rectangle {
            visible: window.code.length > 0 && !window.host
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: "black"
            VideoView {
                id: player
                anchors.fill: parent
            }
            Label {
                anchors.centerIn: parent
                visible: player.pictureSize.width <= 0
                text: window.bound ? "等待房主共享画面…" : "正在连接房间…"
            }
        }

        Label {
            visible: window.host
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: call.sharing ? "共享中。可以切回游戏继续玩。"
                : call.choosing ? "请在安卓系统弹窗中确认共享范围。"
                : "先打开游戏，再开始共享。系统提供单个应用的选项时，选择游戏。"
        }
        Button {
            visible: window.host
            enabled: window.bound && call.state === CallController.InRoom && !call.choosing
            Layout.fillWidth: true
            Layout.preferredHeight: 48
            text: call.sharing ? "停止共享" : "开始共享"
            onClicked: {
                if (call.sharing) call.stopSharing()
                else {
                    call.shareSize = "720"
                    call.shareFrameRate = 30
                    call.share(false, false)
                }
            }
        }

        Label {
            visible: text.length > 0
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: "#b9c5d4"
            text: window.connecting ? "正在连接房间…" : window.leaving ? "正在离开房间…"
                : window.message || (window.code.length ? call.notice : "")
        }

        Item {
            visible: window.code.length === 0 || window.host
            Layout.fillHeight: true
        }
    }
}
