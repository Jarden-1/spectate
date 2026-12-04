import QtCore
import QtQml.Models
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Controls.impl
import QtQuick.Dialogs
import QtQuick.Layouts
import Ratcast.Call
import Ratcast.Video

ApplicationWindow {
    id: root
    required property string gameWindow
    required property string roomApi
    required property string testVersion
    property string embeddedKey: ""
    property bool overlayProtected: false
    property bool speakerProtected: false
    property bool chatProtected: false
    property bool quickChatProtected: false
    property bool toastProtected: false
    property bool motionEnabled: true
    property bool gameFocused: false
    readonly property bool embedded: embeddedKey.length !== 0
    property int placementRevision: 0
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
    property bool gameShutdown: false
    property bool mayClose: false
    property var pendingRoomClose: null
    property bool copied: false
    property bool settingsOpen: false
    property Item hoveredCommand: null
    property int panelWidth: 520
    property int panelHeight: 230
    readonly property int compactWidth: 218
    property var speakerNames: []
    property string cameraPeer: ""
    property string watchedPeer: ""
    readonly property bool joined: call.state === CallController.InRoom
    readonly property bool watching: joined && !hosting
    readonly property string toolbarNotice: (!toastProtected && copied ? "房间号已复制" : "")
        || arrivalNotice || status || call.notice
    readonly property bool hostControlsVisible: gameFocused && hosting && joined && call.sharing
    property int fps: 0
    property real lastFrames: 0
    property real lastSample: 0
    property real lastFrame: 0
    property bool hasPicture: false
    property bool stalled: false
    property int fpsSamples: 0

    width: panelWidth
    height: panelHeight
    minimumWidth: hosting ? 200 : 420
    minimumHeight: 44
    flags: Qt.Window | Qt.FramelessWindowHint
    visible: !embedded || (hostControlsVisible && overlayProtected)
    title: "Bazzar Spectate · 观战"
    color: "transparent"
    Material.theme: Material.Dark
    Material.accent: "#d5a355"
    Material.background: "#211710"
    Material.foreground: "#f4dec1"

    Behavior on width {
        enabled: root.hostControlsVisible && root.motionEnabled
        NumberAnimation { duration: 170; easing.type: Easing.OutCubic }
    }
    Behavior on height {
        enabled: root.hostControlsVisible && root.motionEnabled
        NumberAnimation { duration: 170; easing.type: Easing.OutCubic }
    }

    Settings {
        id: preferences
        category: "spectate"
        property url recordingFolder
        property bool showFps: true
        property bool leaveSound: false
        property bool mirrorSelf: true
        property bool recordGameSound: false
    }

    function requestRoom(asHost, requestedCode) {
        if (opening || call.state !== CallController.Idle)
            return
        if (asHost && !overlayProtected) {
            status = "无法隔离房主控件，未开始共享。"
            return
        }
        const number = (requestedCode || invite.text).trim().toUpperCase()
        if (!asHost && !validRoomCode(number)) {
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
                        (!validRoomCode(reply.code) || typeof reply.ownerToken !== "string")))
                    throw new Error("invalid room response")
                roomCode = asHost ? reply.code : number
                ownerToken = asHost ? reply.ownerToken : ""
                hosting = asHost
                status = ""
                call.muted = true
                call.camera = false
                if (root.embedded) call.setEmbeddedOutputEnabled(!asHost)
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
                        collapsed = false
                        positionRoom()
                        copyRoomCode()
                        toolbarTimer.restart()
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

    function validRoomCode(code) {
        return typeof code === "string" && /^[23456789ABCDEFGHJKLMNPQRSTUVWXYZ]{8}$/.test(code)
    }

    function copyRoomCode() {
        if (call.state === CallController.Idle || !validRoomCode(root.roomCode))
            return
        call.copy(root.roomCode)
        root.copied = true
        copyTimer.restart()
    }

    function command(request) {
        switch (request.action) {
        case "host": requestRoom(true); break
        case "join": requestRoom(false, request.value); break
        case "leave":
            if (opening && requestTimer.request) requestTimer.request.abort()
            if (call.state !== CallController.Idle) call.leave()
            break
        case "name": call.name = request.value; break
        case "mic": call.muted = !call.muted; break
        case "camera": call.camera = !call.camera; break
        case "cameraPeer": call.setEmbeddedCamera(request.value); break
        case "chat": if (request.value.trim()) call.say(request.value); break
        case "reading": call.chat.reading = request.value === "true"; break
        case "micDevice": call.microphoneDevice = request.value; break
        case "speakerDevice": call.speakerDevice = request.value; break
        case "cameraDevice": call.cameraDevice = request.value; break
        case "devices": call.listDevices(); break
        case "mirror": preferences.mirrorSelf = !preferences.mirrorSelf; break
        case "fps": preferences.showFps = !preferences.showFps; break
        case "gameVolume": call.shareVolume = Number(request.value); break
        case "folder": recordingFolder.open(); break
        case "update": call.launchTestUpdater(); break
        case "recordFolder": call.showRecorded(); break
        case "record":
            if (call.recording.length) call.stopRecording()
            else if (root.watching) call.recordGameWithSound(preferences.recordingFolder, preferences.recordGameSound)
            break
        case "recordSound": preferences.recordGameSound = !preferences.recordGameSound; break
        case "close":
            gameShutdown = true
            if (!opening && !pendingRoomClose && call.state === CallController.Idle) Qt.quit()
            else root.close()
            break
        }
    }

    Component.onCompleted: if (embedded) call.setEmbeddedFrames(embeddedKey)
    Timer {
        running: root.embedded
        interval: 100
        repeat: true
        onTriggered: {
            for (const request of gameChannel.commands()) root.command(request)
            gameChannel.publish(JSON.stringify({
                status: root.status || call.notice, hosting: root.hosting && call.sharing,
                joining: root.opening || call.state === CallController.Joining, joined: root.joined,
                name: call.name, roomCode: root.hosting ? "" : root.roomCode,
                muted: call.muted, camera: call.camera, volume: call.shareVolume,
                members: call.embeddedMembers(), messages: call.embeddedMessages(), unread: call.chat.unread,
                mics: call.microphoneDevices, speakers: call.speakerDevices, cameras: call.cameraDevices,
                micId: call.microphoneDevice, speakerId: call.speakerDevice, cameraId: call.cameraDevice,
                mirror: preferences.mirrorSelf, showFps: preferences.showFps, recorded: call.recorded,
                recording: call.recording.length > 0, recordingFolder: preferences.recordingFolder.toString(),
                recordSound: preferences.recordGameSound, version: root.testVersion
            }))
        }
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
        if (settingsOpen && hosting) {
            panelWidth = 515
            panelHeight = 495
        } else if (hosting) {
            panelWidth = collapsed ? compactWidth : 564
            panelHeight = collapsed ? (toolbarNotice ? 72 : 44)
                : membersVisible ? 260 : toolbarNotice ? 150 : 123
        } else if (settingsOpen) {
            panelHeight = Math.max(panelHeight, 495)
        } else if (call.state !== CallController.Idle) {
            panelWidth = Math.min(1140, Screen.desktopAvailableWidth - 60)
            panelHeight = Math.min(770, Screen.desktopAvailableHeight - 60)
        } else {
            panelWidth = 520
            panelHeight = 230
        }
        ++placementRevision
    }

    onChatVisibleChanged: {
        call.chat.reading = chatVisible
        if (chatVisible && hosting)
            Qt.callLater(function() { if (root.chatVisible) chatWindow.requestActivate() })
    }
    onMembersVisibleChanged: updateToolbar()
    onSettingsOpenChanged: updateToolbar()
    onToolbarNoticeChanged: if (hosting && !settingsOpen) positionRoom()

    function updateToolbar() {
        positionRoom()
        if (hosting && joined && !collapsed && !settingsOpen && !membersVisible && !toolbarHover.hovered)
            toolbarTimer.restart()
        else
            toolbarTimer.stop()
    }

    function togglePanel() {
        collapsed = !collapsed
        updateToolbar()
    }

    function refreshMembers() {
        const active = []
        const available = []
        for (let i = 0; i < roster.count; ++i) {
            const person = roster.objectAt(i)
            if (!person || person.reconnecting)
                continue
            if (person.speaking)
                active.push(person.name || person.peer)
            if (person.camera && person.cameraShown)
                available.push(person)
        }
        speakerNames = active
        const previous = available.find(person => person.peerId === speakerDock.cameraPeer)
        const next = previous && previous.speaking ? previous
            : available.find(person => person.speaking) || previous || available[0]
        const candidate = next ? next.peerId : ""
        if (!previous) {
            cameraSwitch.stop()
            speakerDock.cameraPeer = candidate
            speakerDock.cameraName = next ? next.name || next.peer : ""
        } else if (candidate !== speakerDock.cameraPeer) {
            if (!cameraSwitch.running || cameraSwitch.peer !== candidate) {
                cameraSwitch.peer = candidate
                cameraSwitch.name = next.name || next.peer
                cameraSwitch.restart()
            }
        } else {
            cameraSwitch.stop()
            speakerDock.cameraName = previous.name || previous.peer
        }
    }

    function send(field) {
        const text = field.text.trim()
        if (text.length && call.say(text))
            field.clear()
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
        if (gameShutdown) Qt.callLater(Qt.quit)
        else Qt.callLater(root.close)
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
    Timer { id: copyTimer; interval: 1600; onTriggered: root.copied = false }
    Timer {
        id: toolbarTimer
        interval: 3200
        onTriggered: if (root.hosting && root.joined && !root.settingsOpen &&
                         !root.membersVisible && !toolbarHover.hovered)
            root.togglePanel()
    }
    Timer {
        id: cameraSwitch
        interval: 750
        property string peer
        property string name
        onTriggered: {
            speakerDock.cameraPeer = peer
            speakerDock.cameraName = name
            root.refreshMembers()
        }
    }
    Timer {
        running: call.state === CallController.Joining
        interval: 20000
        onTriggered: {
            call.leave()
            root.status = "暂时连不上房主，请确认房主仍在线"
        }
    }
    Timer {
        running: root.watching && !root.embedded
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
        video: root.embedded ? null : picture
        preview: camera && root.joined
            ? (root.hosting ? (speakerDock.showingCamera && !speakerDock.cameraPeer ? dockSelf : null)
                            : (!root.embedded ? selfPicture : null))
            : null
        onCameraChanged: {
            if (!camera) {
                selfPicture.clear()
                dockSelf.clear()
            }
        }
        onStateChanged: {
            if (state === CallController.InRoom && !root.hosting)
                root.status = root.embedded ? "" : "等待房主画面…"
            if (state !== CallController.Idle)
                return
            root.closeRoom()
            root.hosting = false
            root.collapsed = false
            root.chatVisible = false
            root.membersVisible = false
            root.cameraPeer = ""
            quickChat.reset()
            hostChat.clearDraft()
            root.settingsOpen = false
            speakerDock.mode = "summary"
            speakerDock.cameraPeer = ""
            speakerDock.cameraName = ""
            root.speakerNames = []
            cameraSwitch.stop()
            toolbarTimer.stop()
            call.setEmbeddedOutputEnabled(false)
            call.clearEmbeddedFrames()
            root.watchedPeer = ""
            root.arrivalNotice = ""
            root.copied = false
            copyTimer.stop()
            events.clear()
            root.status = notice
            root.positionRoom()
        }
        onWatchingChanged: {
            if (watching.length) root.watchedPeer = watching
            else if (root.embedded) call.clearEmbeddedVideo()
        }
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

    Shortcut {
        sequence: "Esc"
        enabled: !root.opening
        onActivated: {
            if (root.settingsOpen)
                root.settingsOpen = false
            else if (root.hosting && root.chatVisible)
                root.chatVisible = false
            else if (root.hosting && root.membersVisible)
                root.membersVisible = false
            else if (root.hosting && root.joined && !root.collapsed)
                root.togglePanel()
            else if (call.state === CallController.Idle)
                root.close()
        }
    }

    component SpectateButton: Button {
        id: control
        property bool destructive: false
        implicitHeight: 33
        padding: 8
        leftPadding: 12
        rightPadding: 12
        font.bold: true
        contentItem: Text {
            text: control.text
            font: control.font
            color: control.enabled ? (control.highlighted ? "#ffebbe" : "#f4d4a0") : "#8c7b6b"
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
        background: Rectangle {
            radius: 8
            border.width: 1
            border.color: control.activeFocus ? "#ffe2a1" : control.hovered ? "#e4b174" : "#936130"
            gradient: Gradient {
                GradientStop {
                    position: 0
                    color: control.destructive ? "#733a29" : control.highlighted ? "#754f28" : "#523821"
                }
                GradientStop {
                    position: 1
                    color: control.down ? "#422614" : control.destructive ? "#3c211a" : "#24180f"
                }
            }
        }
    }

    component RoomIcon: SpectateButton {
        id: shortcut
        required property string glyph
        property real glyphRotation: 0
        property bool selected: false
        property string caption: text
        property bool compactIcon: false
        property bool toolbarAction: false
        property bool voiceActive: false
        highlighted: selected
        implicitWidth: compactIcon ? 40 : 56
        implicitHeight: compactIcon ? 40 : 48
        padding: compactIcon ? 4 : 5
        Accessible.name: text
        Accessible.description: text
        ToolTip.visible: !toolbarAction && (hovered || visualFocus)
        ToolTip.text: text
        ToolTip.delay: 500
        onHoveredChanged: if (toolbarAction) {
            if (hovered) root.hoveredCommand = shortcut
            else if (root.hoveredCommand === shortcut) root.hoveredCommand = null
        }
        background: Rectangle {
            radius: 8
            color: shortcut.down ? "#68432a" : shortcut.hovered || shortcut.selected ? "#513522" : "transparent"
            border.color: shortcut.visualFocus ? "#ffe2a1" : "transparent"
        }
        contentItem: ColumnLayout {
            spacing: 1
            Item {
                Layout.alignment: Qt.AlignHCenter
                implicitWidth: shortcut.voiceActive ? 32 : shortcut.compactIcon ? 20 : 24
                implicitHeight: shortcut.compactIcon ? 20 : 24
                IconImage {
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    source: Qt.resolvedUrl("icons/" + shortcut.glyph + ".svg")
                    color: shortcut.selected ? "#ffe8b8" : "#e7c497"
                    sourceSize.width: shortcut.compactIcon ? 20 : 24
                    sourceSize.height: shortcut.compactIcon ? 20 : 24
                    rotation: shortcut.glyphRotation
                }
                Loader {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    active: shortcut.voiceActive && shortcut.visible
                    sourceComponent: VoiceBars {}
                }
            }
            Label {
                visible: !shortcut.compactIcon
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                font.pixelSize: 12
                text: shortcut.caption
                color: "#f4d4a0"
            }
        }
    }

    component VoiceBars: Row {
        id: bars
        spacing: 1
        Repeater {
            model: [270, 220, 310]
            Rectangle {
                id: voiceBar
                required property int modelData
                width: 2
                height: 11
                radius: 1
                color: "#9ad9ad"
                transform: Scale {
                    id: amplitude
                    origin.y: 11
                    yScale: 0.7
                }
                SequentialAnimation {
                    running: bars.visible && root.motionEnabled
                    loops: Animation.Infinite
                    NumberAnimation { target: amplitude; property: "yScale"; from: .35; to: 1; duration: voiceBar.modelData; easing.type: Easing.InOutSine }
                    NumberAnimation { target: amplitude; property: "yScale"; from: 1; to: .35; duration: voiceBar.modelData; easing.type: Easing.InOutSine }
                }
            }
        }
    }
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
            required property bool cameraShown
            onNameChanged: Qt.callLater(root.refreshMembers)
            onSpeakingChanged: Qt.callLater(root.refreshMembers)
            onReconnectingChanged: Qt.callLater(root.refreshMembers)
            onCameraChanged: {
                if (!camera && root.cameraPeer === peerId) root.cameraPeer = ""
                Qt.callLater(root.refreshMembers)
            }
            onCameraShownChanged: Qt.callLater(root.refreshMembers)
        }
    }

    HoverHandler {
        id: toolbarHover
        parent: root.contentItem.parent
        onHoveredChanged: {
            if (!root.hosting || !root.joined || root.settingsOpen)
                return
            if (hovered && root.collapsed)
                root.togglePanel()
            else if (root.collapsed === false)
                root.updateToolbar()
        }
    }

    header: ToolBar {
        implicitHeight: 44
        background: Item {}
        RowLayout {
            anchors.centerIn: parent
            width: root.hosting && !root.settingsOpen ? root.compactWidth - 18 : parent.width - 24
            height: parent.height
            spacing: 7
            Rectangle {
                Layout.preferredWidth: 8
                Layout.preferredHeight: 8
                Layout.rightMargin: 3
                rotation: 45
                color: root.hosting && root.joined ? "#e4ab58" : "#81572e"
            }
            Label {
                Layout.fillWidth: true
                elide: Text.ElideRight
                color: "#ffda96"
                font.pixelSize: root.hosting && !root.settingsOpen ? 13 : 17
                font.bold: true
                text: root.settingsOpen ? "观战设置" : root.hosting && root.joined
                    ? "正在共享 · " + roster.count + " 人"
                    : root.joined ? "观战 · " + root.roomCode : "观战"
                DragHandler {
                    target: null
                    enabled: !root.hosting
                    onActiveChanged: if (active) root.startSystemMove()
                }
            }
            Label {
                visible: !root.hosting && !root.settingsOpen && call.recording.length > 0
                text: "录制中"
                color: "#ff8d76"
            }
            RoomIcon {
                visible: !root.hosting && !root.settingsOpen
                glyph: "settings"
                compactIcon: true
                text: "设置"
                onClicked: {
                    call.listDevices()
                    root.settingsOpen = true
                }
            }
            SpectateButton {
                visible: !root.settingsOpen && call.state !== CallController.Idle
                text: root.hosting ? "结束共享" : "离开"
                destructive: true
                onVisualFocusChanged: if (visualFocus && root.hosting && root.collapsed) root.togglePanel()
                onClicked: call.leave()
            }
            RoomIcon {
                visible: !root.settingsOpen && call.state === CallController.Idle
                glyph: "x"
                compactIcon: true
                text: "关闭"
                onClicked: root.close()
            }
            SpectateButton {
                visible: root.settingsOpen
                text: "返回"
                onClicked: root.settingsOpen = false
            }
        }
    }

    background: Rectangle {
        radius: 12
        color: "#f5251b15"
        border.color: "#785536"
        border.width: 1
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: root.collapsed ? 7 : 12
        visible: !root.settingsOpen
        spacing: 7

        Label {
            visible: root.toolbarNotice.length > 0
            Layout.fillWidth: true
            elide: Text.ElideRight
            textFormat: Text.PlainText
            text: root.toolbarNotice
            color: root.copied || root.arrivalNotice ? "#ffca80" : "#f4dec1"
        }
        Label {
            visible: root.watching && text.length > 0 && !root.copied && !root.arrivalNotice.length
            Layout.fillWidth: true
            elide: Text.ElideRight
            color: "#e7bc7c"
            text: root.speakerNames.length ? "正在说话　" + root.speakerNames.join("、") : ""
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
                SpectateButton { text: "加入房间"; enabled: !root.opening; onClicked: root.requestRoom(false) }
                SpectateButton {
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
            spacing: 3
            Label {
                text: root.roomCode
                font.bold: true
                font.pixelSize: root.hosting ? 15 : 19
                font.letterSpacing: 1
                color: "#ffda96"
            }
            RoomIcon {
                glyph: root.copied ? "check" : "copy"
                text: root.copied ? "已复制" : "复制房间号"
                compactIcon: root.hosting
                toolbarAction: root.hosting
                onClicked: root.copyRoomCode()
            }
            Item { Layout.fillWidth: true }
            RoomActions { visible: root.hosting }
            RoomIcon {
                glyph: "users"
                text: "成员 · " + roster.count
                caption: "成员 " + roster.count
                compactIcon: root.hosting
                toolbarAction: root.hosting
                selected: root.membersVisible
                onClicked: root.membersVisible = !root.membersVisible
            }
            RoomIcon {
                glyph: "message-square"
                text: call.chat.unread > 0 ? "聊天 " + call.chat.unread : "聊天"
                enabled: !root.hosting || root.chatProtected
                compactIcon: root.hosting
                toolbarAction: root.hosting
                selected: root.chatVisible
                onClicked: root.chatVisible = !root.chatVisible
            }
            RoomIcon {
                visible: root.hosting
                glyph: "settings"
                text: "设置"
                compactIcon: true
                toolbarAction: true
                onClicked: {
                    call.listDevices()
                    root.settingsOpen = true
                }
            }
        }

        Label {
            visible: root.hosting && root.joined && !root.collapsed
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredHeight: 14
            color: "#ddbd95"
            font.pixelSize: 11
            text: root.hoveredCommand && root.hoveredCommand.visible ? root.hoveredCommand.text : ""
        }
        RowLayout {
            visible: root.joined && !root.collapsed && (!root.hosting || root.membersVisible)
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
                        SpectateButton {
                            visible: !root.hosting && camera && cameraShown
                            text: root.cameraPeer === peerId ? "收起" : "看摄像头"
                            onClicked: root.cameraPeer = root.cameraPeer === peerId ? "" : peerId
                        }
                    }
                }
                Label {
                    visible: root.membersVisible && roster.count === 0
                    color: "#ceb08b"
                    text: "暂无观众"
                }

                ChatBody {
                    visible: root.watching && root.chatVisible
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                }
                Item { visible: root.hosting || !root.chatVisible; Layout.fillHeight: true }
            }

            ColumnLayout {
                visible: !root.hosting && (call.camera || root.cameraPeer !== "")
                Layout.preferredWidth: 185
                Item {
                    id: cameraSlot
                    visible: call.camera
                    Layout.fillWidth: true
                    Layout.preferredHeight: 120
                }
                RoomIcon {
                    visible: root.cameraPeer !== ""
                    glyph: "x"
                    text: "收起对方摄像头"
                    onClicked: root.cameraPeer = ""
                }
                VideoView {
                    id: face
                    visible: root.cameraPeer !== ""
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

        RoomActions {
            visible: root.watching
            Layout.fillWidth: true
        }
    }

    component RoomActions: RowLayout {
        spacing: 2
        RoomIcon {
            glyph: call.muted ? "mic-off" : "mic"
            text: call.muted ? "打开麦克风" : "关闭麦克风"
            compactIcon: true
            toolbarAction: root.hosting
            voiceActive: !call.muted && call.speaking
            selected: !call.muted
            onClicked: call.muted = !call.muted
        }
        RoomIcon {
            glyph: call.camera ? "video" : "video-off"
            text: call.camera ? "关闭摄像头" : "打开摄像头"
            compactIcon: true
            toolbarAction: root.hosting
            selected: call.camera
            onClicked: {
                call.camera = !call.camera
                if (root.hosting && call.camera)
                    speakerDock.mode = "camera"
            }
        }
        RoomIcon {
            glyph: call.recording.length ? "square" : "circle-dot"
            text: call.recording.length ? "停止录制 · " + call.recordingTime + " 秒" : "开始录制"
            compactIcon: true
            toolbarAction: root.hosting
            selected: call.recording.length > 0
            enabled: !!call.recording.length || call.sharing || !!picture.pictureSize.width
            onClicked: call.recording.length ? call.stopRecording()
                : call.recordGameWithSound(preferences.recordingFolder, preferences.recordGameSound)
        }
        RoomIcon {
            visible: root.hosting
            glyph: call.gameSound ? "volume-2" : "volume-x"
            text: call.gameSound ? "关闭游戏声" : "开启游戏声"
            compactIcon: true
            toolbarAction: true
            selected: call.gameSound
            onClicked: call.setGameSound(!call.gameSound)
        }
        RoomIcon {
            visible: call.recorded.length > 0
            glyph: "folder-open"
            text: "打开录制目录"
            compactIcon: true
            toolbarAction: root.hosting
            onClicked: call.showRecorded()
        }
    }

    component ChatBody: ColumnLayout {
        id: chatBody
        spacing: 8
        function clearDraft() { message.clear() }
        function focusMessage() { message.forceActiveFocus() }

        ListView {
            id: history
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: call.chat
            spacing: 8
            onCountChanged: Qt.callLater(positionViewAtEnd)
            onVisibleChanged: if (visible) positionViewAtEnd()
            delegate: Column {
                id: chatRow
                required property var model
                required property string name
                required property string peer
                required property bool mine
                width: ListView.view.width - 6
                spacing: 4
                Label {
                    width: parent.width
                    horizontalAlignment: chatRow.mine ? Text.AlignRight : Text.AlignLeft
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                    color: "#ddbd95"
                    text: chatRow.mine ? "你" : chatRow.name || chatRow.peer
                }
                Label {
                    anchors.right: chatRow.mine ? chatRow.right : undefined
                    width: Math.min(implicitWidth, parent.width)
                    padding: 8
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    text: chatRow.model.text
                    background: Rectangle {
                        radius: 8
                        color: chatRow.mine ? "#604125" : "#3b2a21"
                    }
                }
            }
            ScrollBar.vertical: ScrollBar {}
            Label {
                anchors.centerIn: parent
                visible: history.count === 0
                color: "#ceb08b"
                text: "还没有房间消息"
            }
        }
        ListView {
            visible: events.count > 0
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(contentHeight, 40)
            clip: true
            model: events
            onCountChanged: Qt.callLater(positionViewAtEnd)
            delegate: Label {
                required property string line
                text: line
                textFormat: Text.PlainText
                color: "#c9a881"
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            TextField {
                id: message
                Layout.fillWidth: true
                maximumLength: 500
                placeholderText: "输入房间消息"
                Accessible.name: "房间消息"
                onAccepted: root.send(message)
            }
            RoomIcon {
                glyph: "send"
                text: "发送消息"
                compactIcon: true
                enabled: !!message.text.trim()
                onClicked: root.send(message)
            }
        }
    }

    Window {
        id: chatWindow
        objectName: "spectateChat"
        flags: Qt.Tool | Qt.FramelessWindowHint
        visible: root.hostControlsVisible && root.chatProtected && root.chatVisible
        title: "房间聊天"
        color: "transparent"
        width: Math.min(468, root.screen.width - 36)
        height: Math.min(410, root.screen.height - 100)
        Material.theme: Material.Dark
        Material.accent: "#d5a355"
        Material.foreground: "#f4dec1"
        onActiveChanged: if (active) hostChat.focusMessage()
        onClosing: root.chatVisible = false
        Shortcut { sequence: "Esc"; onActivated: root.chatVisible = false }

        Rectangle {
            anchors.fill: parent
            radius: 14
            color: "#fc251b15"
            border.color: "#785536"
        }
        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 14
            spacing: 9
            opacity: chatWindow.visible ? 1 : 0
            Behavior on opacity {
                enabled: root.motionEnabled
                NumberAnimation { duration: 145; easing.type: Easing.OutCubic }
            }
            RowLayout {
                Layout.fillWidth: true
                Label { Layout.fillWidth: true; text: "房间聊天"; font.pixelSize: 18; font.bold: true }
                RoomIcon {
                    glyph: "x"
                    text: "关闭聊天"
                    compactIcon: true
                    onClicked: root.chatVisible = false
                }
            }
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: "#553c2a" }
            ChatBody {
                id: hostChat
                Layout.fillWidth: true
                Layout.fillHeight: true
            }
        }
    }

    Window {
        id: quickChat
        objectName: "spectateQuickChat"
        property bool expanded: false
        property string incomingName: ""
        property string incomingText: ""
        readonly property bool showingMessage: !!incomingText && !root.chatVisible
        flags: Qt.Tool | Qt.FramelessWindowHint
        visible: root.hostControlsVisible && root.quickChatProtected
        width: expanded || showingMessage ? 280 : quickHover.hovered || disclosure.visualFocus ? 113 : 40
        height: quickContent.implicitHeight
        color: "transparent"
        title: "弹幕"
        Material.theme: Material.Dark
        Material.accent: "#d5a355"
        Material.foreground: "#f4dec1"

        function reset() {
            expanded = false
            incomingName = ""
            incomingText = ""
            draft.clear()
            recentMessage.stop()
        }

        Connections {
            target: call.chat
            function onRemoteMessage(name, text) {
                if (!root.hosting || root.chatVisible)
                    return
                quickChat.incomingName = name
                quickChat.incomingText = text.replace(/\s+/g, " ").trim()
                recentMessage.restart()
            }
        }
        Timer { id: recentMessage; interval: 5000; onTriggered: quickChat.incomingText = "" }
        Shortcut {
            sequence: "Esc"
            enabled: quickChat.expanded
            onActivated: quickChat.expanded = false
        }
        HoverHandler { id: quickHover }
        ColumnLayout {
            id: quickContent
            anchors.fill: parent
            spacing: 5
            Label {
                visible: quickChat.showingMessage
                Layout.fillWidth: true
                padding: 9
                elide: Text.ElideRight
                textFormat: Text.PlainText
                text: quickChat.incomingName + "  " + quickChat.incomingText
                color: "#fff0d7"
                background: Rectangle { radius: 9; color: "#f039291f" }
            }
            SpectateButton {
                id: disclosure
                Layout.preferredWidth: quickChat.expanded || quickHover.hovered || visualFocus ? 113 : 40
                Layout.preferredHeight: 36
                text: quickChat.expanded ? "收起弹幕" : "展开弹幕"
                Accessible.name: text
                contentItem: RowLayout {
                    spacing: 4
                    IconImage {
                        Layout.alignment: Qt.AlignVCenter
                        source: Qt.resolvedUrl("icons/chevron.svg")
                        sourceSize.width: 16
                        sourceSize.height: 16
                        rotation: quickChat.expanded ? 90 : -90
                        color: "#eed0a2"
                    }
                    Label {
                        visible: quickChat.expanded || quickHover.hovered || disclosure.visualFocus
                        text: disclosure.text
                    }
                }
                onClicked: quickChat.expanded = !quickChat.expanded
            }
            RowLayout {
                visible: quickChat.expanded
                Layout.fillWidth: true
                spacing: 4
                TextField {
                    id: draft
                    Layout.fillWidth: true
                    maximumLength: 500
                    placeholderText: "说点什么…"
                    Accessible.name: "快捷房间消息"
                    onAccepted: root.send(draft)
                    background: Rectangle { radius: 9; color: "#fc2d211b"; border.color: draft.activeFocus ? "#e4b174" : "#785536" }
                }
                RoomIcon {
                    glyph: "send"
                    text: "发送消息"
                    compactIcon: true
                    enabled: !!draft.text.trim()
                    background: Rectangle { radius: 9; color: "#f039291f" }
                    onClicked: root.send(draft)
                }
            }
        }
    }

    Window {
        objectName: "spectateCopyToast"
        flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowDoesNotAcceptFocus | Qt.WindowTransparentForInput
        visible: root.hostControlsVisible && root.toastProtected && (root.copied || toast.opacity > 0)
        width: 154
        height: 42
        color: "transparent"
        title: "房间号已复制"
        Rectangle {
            id: toast
            anchors.fill: parent
            radius: 10
            color: "#f52c211a"
            border.color: "#ac8451"
            opacity: root.copied ? 1 : 0
            Behavior on opacity {
                enabled: root.motionEnabled
                NumberAnimation { duration: 125; easing.type: Easing.OutCubic }
            }
            Row {
                anchors.centerIn: parent
                spacing: 8
                IconImage {
                    source: Qt.resolvedUrl("icons/check.svg")
                    sourceSize.width: 17
                    sourceSize.height: 17
                    color: "#a4deaf"
                }
                Text { text: "房间号已复制"; color: "#fff0d7"; font.pixelSize: 14 }
            }
        }
    }

    Rectangle {
        parent: cameraSlot
        anchors.fill: parent
        visible: root.watching && call.camera
        color: "#120c08"
        border.color: "#aa7745"
        clip: true
        VideoView {
            id: selfPicture
            anchors.fill: parent
            anchors.margins: 1
            transform: Scale {
                origin.x: selfPicture.width / 2
                xScale: preferences.mirrorSelf ? -1 : 1
            }
        }
        Label {
            anchors.centerIn: parent
            visible: !selfPicture.pictureSize.width
            text: "正在开启摄像头…"
        }
        Label {
            anchors.left: parent.left
            anchors.bottom: parent.bottom
            anchors.margins: 5
            padding: 4
            text: "自己"
            background: Rectangle { radius: 3; color: "#d9211710" }
        }
    }

    Window {
        id: speakerDock
        objectName: "spectateSpeakerDock"
        property string mode: "summary"
        property string cameraPeer: ""
        property string cameraName: ""
        readonly property bool showingCamera: visible && mode === "camera"
        readonly property bool toolsVisible: mode !== "tab" && (dockHover.hovered || showingCamera)
        property var activeNames: call.speaking && !call.muted
            ? ["你"].concat(root.speakerNames) : root.speakerNames
        flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowDoesNotAcceptFocus
        visible: root.hostControlsVisible && root.speakerProtected
        width: mode === "tab" ? 32 : 264
        height: mode === "tab" ? 48 : showingCamera ? 218 : toolsVisible ? 70 : 36
        onWidthChanged: ++root.placementRevision
        color: "transparent"
        Material.theme: Material.Dark
        Material.accent: "#d5a355"
        Material.foreground: "#f4dec1"
        title: "观战通话"

        Rectangle {
            anchors.fill: parent
            radius: 10
            color: "#f5271b14"
            border.color: "#785536"
        }
        HoverHandler { id: dockHover }
        RoomIcon {
            anchors.centerIn: parent
            visible: speakerDock.mode === "tab"
            compactIcon: true
            glyph: "chevron"
            glyphRotation: 90
            text: "打开通话面板"
            onClicked: speakerDock.mode = "summary"
        }
        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 1
            spacing: 0
            visible: speakerDock.mode !== "tab"
            RowLayout {
                visible: speakerDock.toolsVisible
                Layout.fillWidth: true
                Layout.leftMargin: 3
                Layout.rightMargin: 3
                RoomIcon {
                    glyph: "minimize"
                    text: "仅显示发言"
                    compactIcon: true
                    selected: speakerDock.mode === "summary"
                    onClicked: speakerDock.mode = "summary"
                }
                RoomIcon {
                    glyph: "video"
                    text: "显示摄像头"
                    compactIcon: true
                    selected: speakerDock.mode === "camera"
                    onClicked: speakerDock.mode = "camera"
                }
                Item { Layout.fillWidth: true }
                RoomIcon {
                    glyph: "chevron"
                    glyphRotation: -90
                    text: "收起到右侧"
                    compactIcon: true
                    onClicked: speakerDock.mode = "tab"
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 3
                Layout.rightMargin: 9
                RoomIcon {
                    glyph: call.muted ? "mic-off" : "mic"
                    text: call.muted ? "打开麦克风" : "关闭麦克风"
                    compactIcon: true
                    selected: !call.muted && call.speaking
                    voiceActive: speakerDock.activeNames.length > 0
                    onClicked: call.muted = !call.muted
                }
                Label {
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                    color: speakerDock.activeNames.length ? "#ffe1a2" : "#d4b99c"
                    text: speakerDock.activeNames.length
                        ? "正在说话 · " + speakerDock.activeNames.join("、") : "暂无发言"
                }
            }
            Rectangle {
                visible: speakerDock.showingCamera
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: "#15100c"
                clip: true
                VideoView {
                    id: dockSelf
                    anchors.fill: parent
                    visible: !speakerDock.cameraPeer && call.camera
                    onVisibleChanged: if (!visible) clear()
                    transform: Scale {
                        origin.x: dockSelf.width / 2
                        xScale: preferences.mirrorSelf ? -1 : 1
                    }
                }
                VideoView {
                    id: dockRemote
                    anchors.fill: parent
                    visible: !!speakerDock.cameraPeer
                    property string attachedPeer: ""
                    readonly property string targetPeer: speakerDock.showingCamera ? speakerDock.cameraPeer : ""
                    onTargetPeerChanged: {
                        if (attachedPeer)
                            call.setCameraView(attachedPeer, null)
                        clear()
                        attachedPeer = targetPeer
                        if (attachedPeer)
                            call.setCameraView(attachedPeer, dockRemote)
                    }
                }
                Label {
                    anchors.centerIn: parent
                    visible: speakerDock.cameraPeer ? !dockRemote.pictureSize.width : !dockSelf.pictureSize.width
                    color: "#d4b99c"
                    text: speakerDock.cameraPeer ? "正在连接摄像头…"
                        : call.camera ? "正在开启摄像头…" : "摄像头已关闭"
                }
                Label {
                    anchors.left: parent.left
                    anchors.bottom: parent.bottom
                    anchors.margins: 6
                    width: Math.min(implicitWidth, parent.width - 12)
                    visible: !!speakerDock.cameraPeer || call.camera
                    padding: 4
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                    text: speakerDock.cameraPeer ? speakerDock.cameraName : "你"
                    background: Rectangle { radius: 4; color: "#e6271b14" }
                }
            }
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

    Flickable {
        anchors.fill: parent
        anchors.margins: 15
        visible: root.settingsOpen
        clip: true
        contentWidth: width
        contentHeight: settingsContent.implicitHeight
        ScrollBar.vertical: ScrollBar {}
        ColumnLayout {
            id: settingsContent
            width: parent.width
            spacing: 6
            GridLayout {
                Layout.fillWidth: true
                columns: 2
                columnSpacing: 16
                rowSpacing: 2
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
            }
            RowLayout {
                Label {
                    Layout.fillWidth: true
                    elide: Text.ElideMiddle
                    text: preferences.recordingFolder.toString() || "录制目录 · Windows 视频"
                }
                SpectateButton { text: "更改目录"; onClicked: recordingFolder.open() }
            }
            CheckBox {
                text: "观看时显示播放帧率"
                checked: preferences.showFps
                onToggled: preferences.showFps = checked
            }
            CheckBox {
                text: "镜像本地摄像头画面"
                checked: preferences.mirrorSelf
                onToggled: preferences.mirrorSelf = checked
            }
            CheckBox {
                text: "录制时保存游戏声音"
                checked: preferences.recordGameSound
                onToggled: preferences.recordGameSound = checked
            }
            CheckBox {
                text: "观众离开时播放提示音"
                checked: preferences.leaveSound
                onToggled: preferences.leaveSound = checked
            }
            RowLayout {
                Label { Layout.fillWidth: true; text: root.testVersion }
                SpectateButton { text: "检查测试版更新"; onClicked: call.launchTestUpdater() }
            }
        }
    }
}
