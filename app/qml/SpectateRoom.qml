import QtCore
import QtQml.Models
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Dialogs
import QtQuick.Layouts
import Ratcast.Call
import Ratcast.Video

ApplicationWindow {
    id: root
    required property string gameWindow
    required property string roomApi
    property string roomCode: ""
    property string ownerToken: ""
    property string status: ""
    property string arrivalNotice: ""
    property bool opening: false
    property bool hosting: false
    property bool collapsed: false
    property bool chatVisible: false
    property bool membersVisible: false
    property bool quitting: false
    property bool mayClose: false
    property var pendingRoomClose: null
    property bool copied: false
    property string cameraPeer: ""
    property string watchedPeer: ""
    readonly property bool joined: call.state === CallController.InRoom
    readonly property bool watching: joined && !hosting
    property int fps: 0
    property real lastFrames: 0
    property real lastSample: 0
    property real lastFrame: 0
    property bool hasPicture: false
    property bool stalled: false
    property int fpsSamples: 0

    width: 520
    height: 295
    minimumWidth: 480
    minimumHeight: 102
    visible: true
    title: "Bazzar Spectate · 观战"
    color: "#211710"
    Material.theme: Material.Dark
    Material.accent: "#d5a355"
    Material.background: "#211710"
    Material.foreground: "#f4dec1"

    Settings {
        id: preferences
        category: "spectate"
        property url recordingFolder
        property bool showFps: true
        property bool leaveSound: false
    }

    function requestRoom(asHost) {
        if (opening || call.state !== CallController.Idle)
            return
        const number = invite.text.trim().toUpperCase()
        if (!asHost && !/^[23456789ABCDEFGHJKLMNPQRSTUVWXYZ]{8}$/.test(number)) {
            status = "请输入八位房间号"
            return
        }
        opening = true
        status = "正在连接房间…"
        const request = new XMLHttpRequest()
        request.open(asHost ? "POST" : "GET", roomApi + "/rooms" + (asHost ? "" : "/" + number))
        request.onreadystatechange = function() {
            if (request.readyState !== XMLHttpRequest.DONE)
                return
            requestTimer.stop()
            requestTimer.request = null
            opening = false
            if (request.status !== (asHost ? 201 : 200)) {
                status = request.status === 404 ? "房间不存在或已结束" : "房间服务连接失败"
                return
            }
            try {
                const reply = JSON.parse(request.responseText)
                if (typeof reply.link !== "string" || (asHost &&
                        (typeof reply.code !== "string" || typeof reply.ownerToken !== "string")))
                    throw new Error("invalid room response")
                roomCode = asHost ? reply.code : number
                ownerToken = asHost ? reply.ownerToken : ""
                hosting = asHost
                status = ""
                call.muted = true
                call.camera = false
                call.openSpectateRoom(reply.link, asHost)
                if (call.state === CallController.Idle) {
                    closeRoom()
                    hosting = false
                    status = call.notice || "加入房间失败"
                } else if (asHost) {
                    call.shareGameWindow(gameWindow)
                    if (!call.sharing) {
                        const reason = call.notice
                        call.leave()
                        status = reason || "无法共享游戏窗口"
                    } else {
                        collapsed = true
                        positionRoom()
                    }
                } else {
                    status = "正在等待房主连接…"
                    positionRoom()
                }
            } catch (error) {
                status = "房间服务返回了无效数据"
            }
        }
        requestTimer.request = request
        requestTimer.restart()
        request.send()
    }

    function closeRoom() {
        if (ownerToken !== "") {
            const request = new XMLHttpRequest()
            request.open("DELETE", roomApi + "/rooms/" + roomCode)
            request.setRequestHeader("Authorization", "Bearer " + ownerToken)
            pendingRoomClose = request
            request.onreadystatechange = function() {
                if (request.readyState !== XMLHttpRequest.DONE || pendingRoomClose !== request)
                    return
                pendingRoomClose = null
                if (quitting)
                    finishClose()
            }
            request.send()
        }
        ownerToken = ""
        roomCode = ""
    }

    function positionRoom() {
        if (hosting) {
            width = collapsed ? 520 : 590
            height = collapsed ? 104 : 550
        } else if (call.state !== CallController.Idle) {
            width = Math.min(1140, Screen.desktopAvailableWidth - 60)
            height = Math.min(770, Screen.desktopAvailableHeight - 60)
        } else {
            width = 520
            height = 295
        }
    }

    function togglePanel() {
        collapsed = !collapsed
        positionRoom()
    }

    function refreshMembers() {
        let active = []
        for (let i = 0; i < roster.count; ++i) {
            const person = roster.objectAt(i)
            if (person && person.speaking && !person.reconnecting)
                active.push(person.name || person.peer)
        }
        speakers.text = active.length ? "正在说话　" + active.join("、") : ""
    }

    function send() {
        const text = message.text.trim()
        if (text.length && call.say(text))
            message.clear()
    }

    function openLink(link) {
        showNormal()
        raise()
        requestActivate()
        return true
    }

    function finishClose() {
        exitTimer.stop()
        mayClose = true
        Qt.callLater(root.close)
    }

    onClosing: event => {
        if (mayClose || (!quitting && !opening && !pendingRoomClose &&
                        call.state === CallController.Idle))
            return
        event.accepted = false
        if (quitting)
            return
        quitting = true
        if (opening && requestTimer.request)
            requestTimer.request.abort()
        if (call.state !== CallController.Idle)
            call.leave()
        if (pendingRoomClose)
            exitTimer.start()
        else
            finishClose()
    }

    Timer {
        id: requestTimer
        interval: 10000
        property var request
        onTriggered: if (request) request.abort()
    }
    Timer { id: exitTimer; interval: 5000; onTriggered: root.finishClose() }
    Timer { id: noticeTimer; interval: 4500; onTriggered: root.arrivalNotice = "" }
    Timer { id: copyTimer; interval: 1800; onTriggered: root.copied = false }
    Timer {
        running: call.state === CallController.Joining
        interval: 20000
        onTriggered: {
            call.leave()
            root.status = "暂时连不上房主，请确认房主仍在线"
        }
    }
    Timer {
        running: root.watching
        interval: 1000
        repeat: true
        onRunningChanged: {
            root.lastFrames = picture.submittedFrames()
            root.lastSample = Date.now()
            root.lastFrame = 0
            root.hasPicture = false
            root.stalled = false
            root.fps = 0
            root.fpsSamples = 0
        }
        onTriggered: {
            const now = Date.now()
            const frames = picture.submittedFrames()
            const count = frames - root.lastFrames
            if (count > 0) {
                root.hasPicture = true
                root.lastFrame = now
            }
            root.fps = Math.round(1000 * count / Math.max(1, now - root.lastSample))
            root.stalled = root.hasPicture && now - root.lastFrame > 2000
            root.lastFrames = frames
            root.lastSample = now
            if (++root.fpsSamples % 5 === 0)
                console.info("Spectate game-video submission FPS", root.fps,
                             picture.pictureSize.width, picture.pictureSize.height)
            if (root.hasPicture && !picture.pictureSize.width && root.joined)
                root.status = "等待房主画面…"
            else if (picture.pictureSize.width)
                root.status = ""
        }
    }

    CallController {
        id: call
        gameCompanion: true
        muted: true
        video: picture
        onStateChanged: {
            if (state === CallController.InRoom && !root.hosting)
                root.status = "等待房主画面…"
            if (state !== CallController.Idle)
                return
            root.closeRoom()
            root.hosting = false
            root.collapsed = false
            root.chatVisible = false
            root.membersVisible = false
            root.cameraPeer = ""
            root.watchedPeer = ""
            root.arrivalNotice = ""
            events.clear()
            root.status = notice
            root.positionRoom()
        }
        onWatchingChanged: if (watching.length) root.watchedPeer = watching
        onSharingChanged: {
            Qt.callLater(function() {
                if (!call.sharing && root.hosting && root.joined && !root.quitting) {
                    call.leave()
                    root.status = "游戏窗口已停止共享"
                }
            })
        }
        onMemberDeparted: (id, name) => {
            if (!root.hosting) {
                if (root.watchedPeer === id) {
                    Qt.callLater(function() {
                        if (root.joined && root.watchedPeer === id) {
                            call.leave()
                            root.status = "房主已结束共享"
                        }
                    })
                }
                return
            }
            root.arrivalNotice = name + " 已离开 · " + roster.count + " 人观看"
            events.append({line: name + " 已离开房间"})
            if (events.count > 20)
                events.remove(0)
            noticeTimer.restart()
            if (preferences.leaveSound)
                call.roomChime()
        }
    }

    ListModel { id: events }
    Instantiator {
        id: roster
        model: call.members
        onObjectAdded: Qt.callLater(root.refreshMembers)
        onObjectRemoved: (index, object) => {
            if (object.peerId === root.cameraPeer)
                root.cameraPeer = ""
            Qt.callLater(root.refreshMembers)
        }
        delegate: QtObject {
            required property string peerId
            required property string peer
            required property string name
            required property bool speaking
            required property bool reconnecting
            required property bool camera
            onSpeakingChanged: Qt.callLater(root.refreshMembers)
            onReconnectingChanged: Qt.callLater(root.refreshMembers)
            onCameraChanged: if (!camera && root.cameraPeer === peerId) root.cameraPeer = ""
        }
    }

    header: ToolBar {
        background: Rectangle { color: "#342318" }
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 16
            anchors.rightMargin: 12
            Label {
                Layout.fillWidth: true
                font.pixelSize: 17
                font.bold: true
                text: root.hosting && root.joined
                    ? "正在共享 · " + (roster.count ? roster.count + " 人观看" : "暂无观众")
                        + (call.recording.length ? " · 录制中" : "")
                    : root.joined ? "观战 · " + root.roomCode : "观战"
            }
            Button {
                visible: root.hosting && root.joined
                text: root.collapsed ? "展开" : "收起"
                onClicked: root.togglePanel()
            }
            Button {
                visible: !root.collapsed
                text: "设置"
                onClicked: settings.open()
            }
            Button {
                visible: call.state !== CallController.Idle
                text: root.hosting ? "停止共享" : "离开"
                Material.background: "#873e32"
                onClicked: call.leave()
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: root.collapsed ? 7 : 16
        spacing: 7

        Label {
            visible: root.arrivalNotice.length > 0
            Layout.fillWidth: true
            elide: Text.ElideRight
            text: root.arrivalNotice
            color: "#ffca80"
        }
        Label {
            id: speakers
            visible: root.joined && text.length > 0 && !root.arrivalNotice.length
            Layout.fillWidth: true
            elide: Text.ElideRight
            color: "#e7bc7c"
        }
        Label {
            visible: root.status.length > 0 || call.notice.length > 0
            Layout.fillWidth: true
            elide: Text.ElideRight
            text: root.status || call.notice
        }

        ColumnLayout {
            visible: call.state === CallController.Idle
            Layout.fillWidth: true
            Label { text: "你的昵称" }
            TextField {
                Layout.fillWidth: true
                text: call.name
                maximumLength: 32
                placeholderText: "输入昵称"
                onEditingFinished: call.name = text.trim()
            }
            RowLayout {
                Layout.fillWidth: true
                TextField {
                    id: invite
                    Layout.fillWidth: true
                    maximumLength: 8
                    placeholderText: "朋友的房间号"
                    onAccepted: root.requestRoom(false)
                }
                Button { text: "加入房间"; enabled: !root.opening; onClicked: root.requestRoom(false) }
                Button {
                    text: "创建房间"
                    highlighted: true
                    enabled: !root.opening
                    onClicked: root.requestRoom(true)
                }
            }
            Item { Layout.fillHeight: true }
        }

        RowLayout {
            visible: root.joined && !root.collapsed
            Layout.fillWidth: true
            Label { text: root.roomCode; font.bold: true }
            Button {
                text: root.copied ? "已复制" : "复制房间号"
                onClicked: { call.copy(root.roomCode); root.copied = true; copyTimer.restart() }
            }
            Item { Layout.fillWidth: true }
            Button { text: "成员 " + roster.count; onClicked: root.membersVisible = !root.membersVisible }
            Button { text: "聊天"; onClicked: root.chatVisible = !root.chatVisible }
        }

        RowLayout {
            visible: root.joined && !root.collapsed
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 12

            Rectangle {
                visible: root.watching
                color: "#120c09"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                VideoView { id: picture; anchors.fill: parent }
                Label {
                    anchors.centerIn: parent
                    visible: !picture.pictureSize.width
                    text: "等待房主画面…"
                }
                Label {
                    visible: preferences.showFps
                    anchors.top: parent.top
                    anchors.right: parent.right
                    anchors.margins: 10
                    padding: 7
                    background: Rectangle { color: "#d9211710"; radius: 4 }
                    text: !root.hasPicture ? "等待画面"
                        : root.stalled ? "画面停滞"
                        : root.fps + " FPS · 提交"
                }
            }

            ColumnLayout {
                visible: root.hosting || root.membersVisible || root.chatVisible
                Layout.fillHeight: true
                Layout.fillWidth: root.hosting
                Layout.preferredWidth: 255
                clip: true

                ListView {
                    visible: root.membersVisible
                    model: call.members
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(contentHeight, 130)
                    clip: true
                    delegate: RowLayout {
                        required property string name
                        required property string peer
                        required property string peerId
                        required property bool speaking
                        required property bool reconnecting
                        required property bool camera
                        required property bool cameraShown
                        width: ListView.view.width
                        Label {
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            text: (name || peer) + (reconnecting ? " · 重连中" : speaking ? " · 说话中" : "")
                        }
                        Button {
                            visible: camera && cameraShown
                            text: root.cameraPeer === peerId ? "收起" : "看摄像头"
                            onClicked: root.cameraPeer = root.cameraPeer === peerId ? "" : peerId
                        }
                    }
                }

                ListView {
                    id: chat
                    visible: root.chatVisible
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    model: call.chat
                    spacing: 6
                    onCountChanged: Qt.callLater(positionViewAtEnd)
                    delegate: Label {
                        required property var model
                        required property string name
                        required property string peer
                        required property bool mine
                        width: ListView.view.width
                        text: (mine ? (call.name || "你") : (name || peer)) + "　" + model.text
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                    }
                    ScrollBar.vertical: ScrollBar {}
                }
                ListView {
                    visible: root.chatVisible && events.count > 0
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(contentHeight, 45)
                    clip: true
                    model: events
                    onCountChanged: Qt.callLater(positionViewAtEnd)
                    delegate: Label { required property string line; text: line; color: "#c9a881" }
                }
                RowLayout {
                    visible: root.chatVisible
                    TextField {
                        id: message
                        Layout.fillWidth: true
                        maximumLength: 500
                        placeholderText: "发送消息"
                        onAccepted: root.send()
                    }
                    Button { text: "发送"; onClicked: root.send() }
                }
                Item { visible: !root.chatVisible; Layout.fillHeight: true }
            }

            ColumnLayout {
                visible: root.cameraPeer !== ""
                Layout.preferredWidth: 185
                Button { text: "收起摄像头"; onClicked: root.cameraPeer = "" }
                VideoView {
                    id: face
                    Layout.fillWidth: true
                    Layout.preferredHeight: 120
                    property string attachedPeer: ""
                    readonly property string targetPeer: root.collapsed ? "" : root.cameraPeer
                    onTargetPeerChanged: {
                        if (attachedPeer)
                            call.setCameraView(attachedPeer, null)
                        clear()
                        attachedPeer = targetPeer
                        if (attachedPeer)
                            call.setCameraView(attachedPeer, face)
                    }
                }
            }
        }

        Flow {
            visible: root.joined && !root.collapsed
            Layout.fillWidth: true
            spacing: 8
            Button {
                text: call.muted ? "打开麦克风" : "关闭麦克风"
                onClicked: call.muted = !call.muted
            }
            Button {
                text: call.camera ? "关闭摄像头" : "打开摄像头"
                onClicked: call.camera = !call.camera
            }
            Button {
                text: call.recording.length ? "停止录制 · " + call.recordingTime + " 秒" : "开始录制"
                enabled: !!call.recording.length || call.sharing || !!picture.pictureSize.width
                onClicked: call.recording.length ? call.stopRecording() : call.recordGame(preferences.recordingFolder)
            }
            Button { visible: call.recorded.length > 0; text: "打开录制目录"; onClicked: call.showRecorded() }
        }
    }

    FolderDialog {
        id: recordingFolder
        title: "选择录制保存目录"
        onAccepted: preferences.recordingFolder = selectedFolder
    }

    component DevicePicker: ComboBox {
        required property var devices
        required property string selected
        signal chosen(string deviceId)
        model: [{ id: "", name: "系统默认" }].concat(devices)
        textRole: "name"
        valueRole: "id"
        currentIndex: Math.max(0, indexOfValue(selected))
        onActivated: chosen(currentValue)
    }

    Dialog {
        id: settings
        anchors.centerIn: parent
        modal: true
        title: "观战设置"
        standardButtons: Dialog.Close
        width: Math.min(root.width - 32, 460)
        onOpened: {
            call.listDevices()
            root.height = Math.max(root.height, 500)
        }
        onClosed: root.positionRoom()
        contentItem: ColumnLayout {
            spacing: 8
            Label { text: "麦克风" }
            DevicePicker {
                Layout.fillWidth: true
                devices: call.microphoneDevices
                selected: call.microphoneDevice
                onChosen: id => call.microphoneDevice = id
            }
            Label { text: "耳机／扬声器" }
            DevicePicker {
                Layout.fillWidth: true
                devices: call.speakerDevices
                selected: call.speakerDevice
                onChosen: id => call.speakerDevice = id
            }
            Label { text: "摄像头" }
            DevicePicker {
                Layout.fillWidth: true
                devices: call.cameraDevices
                selected: call.cameraDevice
                onChosen: id => call.cameraDevice = id
            }
            RowLayout {
                Label {
                    Layout.fillWidth: true
                    elide: Text.ElideMiddle
                    text: preferences.recordingFolder.toString() || "录制目录 · Windows 视频"
                }
                Button { text: "更改目录"; onClicked: recordingFolder.open() }
            }
            CheckBox {
                text: "观看时显示播放帧率"
                checked: preferences.showFps
                onToggled: preferences.showFps = checked
            }
            CheckBox {
                text: "观众离开时播放提示音"
                checked: preferences.leaveSound
                onToggled: preferences.leaveSound = checked
            }
        }
    }
}
