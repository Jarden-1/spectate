import QtCore
import QtQml.Models
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Controls.impl
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Shapes
import Ratcast.Call
import Ratcast.Video

ApplicationWindow {
    id: root
    required property string gameWindow
    required property string roomApi
    required property string testVersion
    property string embeddedKey: ""
    property string practiceRoom: ""
    property int practiceSlot: 0
    property var practiceViewer: null
    readonly property bool practiceMode: practiceRoom.length > 0
    property bool practiceStarted: false
    property bool practiceShown: true
    property bool practiceExiting: false
    property int practiceCreated: 0
    property int selectedPractice: 1
    property bool overlayProtected: false
    property bool speakerProtected: false
    property bool chatProtected: false
    property bool quickChatProtected: false
    property bool toastProtected: false
    property bool toolbarHintProtected: false
    property bool annotationProtected: false
    property int companionPid: 0
    property bool laserActive: false
    property bool laserHold: false
    property bool laserCaptureArmed: false
    property bool laserCaptureError: false
    property string laserCaptureResult: ""
    readonly property list<int> laserKeyCodes: preferences.laserShortcut.length
        ? preferences.laserShortcut.split("+").map(Number)
        : /^F[6-9]$/.test(preferences.laserKey) ? [111 + Number(preferences.laserKey.slice(1))] : [18]
    property var embeddedView: ({ frame: 0, x: 0, y: 0, w: 0, h: 0, overControls: false })
    property double embeddedViewAt: 0
    property point gamePointer: Qt.point(-1, -1)
    property bool standalonePictureReady: false
    property bool motionEnabled: true
    property bool gameFocused: false
    property bool toolbarPointerInside: false
    property bool speakerPointerInside: false
    property bool quickPointerInside: false
    property bool toolbarKeyboard: false
    property int gameWidth: 640
    property size placementArea: Qt.size(640, 480)
    readonly property color gameInk: "#241710"
    readonly property color gameField: "#352317"
    readonly property color gameHover: "#54351e"
    readonly property color gameGold: "#ffd18f"
    readonly property color gameEdge: "#9c682f"
    readonly property color settingsInk: "#f6dfbf"
    readonly property color settingsAmber: "#f2b270"
    readonly property bool embedded: embeddedKey.length !== 0
    property int placementRevision: 0
    property int panelCaptureRevision: 0
    property string roomCode: ""
    property string roomToken: ""
    property bool ownsRoomLease: false
    property int roomLimit: 4
    property int roomCount: 0
    property real roomLeaseAt: 0
    property var roomPoll: null
    property var roomChange: null
    readonly property int settingsRowSpacing: 10
    property string settingsPage: "main"
    property bool returnToSettings: false
    property string offeredVersion: ""
    property string updateMessage: ""
    property real updateCheckAt: 0
    property bool updateChecking: false
    property string stagedVersion: ""
    property bool autoChecked: false
    property string pendingHostLink: ""
    property string status: ""
    property string chatDraft: ""
    property string chatError: ""
    property int chatReply: 0
    property bool chatSent: false
    property string chatJump: ""
    property string arrivalNotice: ""
    property bool opening: false
    property bool discardOpening: false
    property bool hosting: false
    property bool hostReady: false
    property bool devicesListed: false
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
    readonly property real toolbarHintCenter: hoveredCommand
        ? hoveredCommand.mapToItem(null, hoveredCommand.width / 2, 0).x : 0
    property int panelWidth: 520
    property int panelHeight: 230
    readonly property int compactWidth: 164
    readonly property int expandedWidth: Math.min(gameWidth, Math.ceil(hostCommands.implicitWidth) + 12)
    property var speakerNames: []
    property string cameraPeer: ""
    property string watchedPeer: ""
    readonly property bool joined: call.state === CallController.InRoom
    readonly property bool watching: joined && !hosting
    readonly property bool laserAvailable: roomMarks.ready && gameFocused && !settingsOpen &&
        (embedded || hosting ? annotationProtected : true) &&
        (hosting ? call.sharing : watching && roomMarks.guestsEnabled && viewFrame() > 0)
    readonly property string toolbarNotice: (!toastProtected && copied ? "房间号已复制" : "")
        || arrivalNotice || status || call.notice
    readonly property bool hostControlsVisible: gameFocused && hosting && joined && call.sharing
    readonly property bool toolbarEngaged: toolbarPointerInside || (toolbarKeyboard && active)
    readonly property bool toolbarShouldCollapse: hostControlsVisible && !collapsed && !settingsOpen && !toolbarEngaged
    property int fps: 0
    property real lastFrames: 0
    property real lastSample: 0
    property real lastFrame: 0
    property bool hasPicture: false
    property bool stalled: false
    property int fpsSamples: 0

    width: panelWidth
    height: panelHeight
    Behavior on height {
        enabled: root.motionEnabled && root.hostControlsVisible && !root.settingsOpen
        NumberAnimation { duration: 105; easing.type: Easing.OutCubic }
    }
    minimumWidth: settingsOpen && settingsPage !== "main" ? Math.min(360, gameWidth)
        : hosting ? Math.min(compactWidth, gameWidth) : 420
    minimumHeight: hosting ? 40 : 44
    flags: (practiceMode ? Qt.Tool : Qt.Window) | Qt.FramelessWindowHint
    visible: practiceMode ? overlayProtected && practiceShown :
        (!embedded || (gameFocused && overlayProtected && (hostControlsVisible || settingsOpen)))
    title: "Bazzar Spectate · 观战"
    color: "transparent"
    Material.theme: Material.Dark
    Material.accent: "#d5a355"
    Material.background: gameInk
    Material.foreground: "#f1dcc1"
    font.family: "Microsoft YaHei UI"

    Settings {
        id: preferences
        category: "spectate"
        property alias name: call.name
        property url recordingFolder
        property bool showFps: true
        property bool leaveSound: false
        property bool mirrorSelf: true
        property bool recordGameSound: false
        property bool recordRoomVoice: true
        property string skippedTestVersion
        property string recordingResolution: "1080"
        property string recordingFileType: "mp4"
        property point speakerPosition: Qt.point(1, .2)
        property point quickChatPosition: Qt.point(0, 1)
        property string roomClientKey
        property int roomLimit: 4
        property string laserKey: "Alt"
        property string laserShortcut: ""
        property bool practiceNamed: false
        property bool showRoomMarks: true
        property bool inspectCards: true
    }

    function viewFrame() {
        if (hosting) return call.annotationClock()
        if (embedded) return Date.now() - embeddedViewAt < 400 ? embeddedView.frame : 0
        return standalonePictureReady ? picture.submittedCaptureMs() : 0
    }

    function toggleLaser() {
        if (!laserAvailable) return
        laserHold = false
        laserActive = !laserActive
    }

    function beginLaserHold() {
        if (!laserAvailable || laserActive) return
        laserHold = true
        laserActive = true
    }

    function endLaserHold() {
        if (!laserHold) return
        laserHold = false
        laserActive = false
    }

    function cancelLaser() {
        if (laserCaptureArmed) {
            laserCaptureArmed = false
            laserCaptureError = false
        }
        laserHold = false
        laserActive = false
    }

    function finishLaserCapture(keys) {
        if (!laserCaptureArmed || !keys.length) return
        if (keys.length > 2) {
            laserCaptureError = true
            return
        }
        preferences.laserShortcut = Array.from(keys).join("+")
        laserCaptureArmed = false
        laserCaptureError = false
    }

    onLaserCaptureResultChanged: {
        if (!laserCaptureResult.length) return
        finishLaserCapture(laserCaptureResult.split("+"))
        laserCaptureResult = ""
    }

    function laserKeyName(key) {
        if (key >= 48 && key <= 57 || key >= 65 && key <= 90) return String.fromCharCode(key)
        if (key >= 112 && key <= 135) return "F" + (key - 111)
        if (key >= 96 && key <= 105) return "小键盘 " + (key - 96)
        return ({8:"Backspace", 9:"Tab", 13:"Enter", 16:"Shift", 17:"Ctrl", 18:"Alt", 32:"空格",
            33:"Page Up", 34:"Page Down", 35:"End", 36:"Home", 37:"←", 38:"↑", 39:"→", 40:"↓",
            45:"Insert", 46:"Delete", 106:"小键盘 *", 107:"小键盘 +", 108:"小键盘分隔",
            109:"小键盘 -", 110:"小键盘 .", 111:"小键盘 /", 186:";", 187:"=", 188:",", 189:"-",
            190:".", 191:"/", 192:"`", 219:"[", 220:"\\", 221:"]", 222:"'"})[key] || ""
    }

    function openPracticeViewer(slot) {
        if (!practiceViewer || !hosting || !joined || !call.sharing || slot < 1 || slot > 3) return
        practiceCreated = Math.max(practiceCreated, slot)
        selectedPractice = slot
        if (settingsOpen) closeSettingsPage()
        practiceViewer.start(roomCode, slot)
    }

    function returnFromPractice() {
        if (!practiceMode) return
        laserActive = false
        if (settingsOpen) closeSettingsPage()
        practiceViewer.focusGame()
        practiceShown = false
    }

    onHostingChanged: if (!hosting && practiceViewer) {
        practiceViewer.stop()
        practiceCreated = 0
        selectedPractice = 1
    }
    Connections {
        target: root.practiceViewer
        function onFailed() { root.status = "无法启动本机测试观众" }
    }
    Timer {
        interval: 120
        running: root.practiceMode && root.overlayProtected && !root.practiceStarted
        onTriggered: {
            root.practiceStarted = true
            if (!preferences.practiceNamed) {
                root.saveNickname("虚拟观众 " + root.practiceSlot)
                preferences.practiceNamed = true
            }
            root.raise()
            root.requestActivate()
            root.requestRoom(false, root.practiceRoom)
        }
    }

    Timer {
        interval: 100
        running: root.embedded && root.watching && root.embeddedView.frame > 0
        repeat: true
        onTriggered: {
            if (Date.now() - root.embeddedViewAt >= 400)
                root.embeddedView = Object.assign({}, root.embeddedView, { frame: 0 })
        }
    }

    onLaserAvailableChanged: if (!laserAvailable && laserActive) cancelLaser()
    onLaserActiveChanged: {
        ++placementRevision
        if (laserActive && (embedded || hosting)) Qt.callLater(function() {
            if (root.laserActive && annotationSurface.visible) annotationSurface.requestActivate()
        })
    }
    Shortcut {
        sequence: "Escape"
        context: Qt.ApplicationShortcut
        enabled: root.laserActive
        onActivated: root.cancelLaser()
    }

    SpectateMarks {
        id: roomMarks
        roomUrl: root.roomCode.length ? root.roomApi + "/rooms/" + root.roomCode + "/annotations" : ""
        token: root.roomToken
        receiving: root.joined && token.length > 0
        hosting: root.hosting
        showOthers: preferences.showRoomMarks
        frameNow: root.viewFrame
        memberName: function(peer) {
            const member = call.embeddedMembers().find(item => item.id === peer)
            return member ? member.name : ""
        }
    }

    Window {
        id: annotationSurface
        objectName: "spectateAnnotation"
        flags: Qt.Window | Qt.FramelessWindowHint | Qt.Tool
        color: root.laserActive ? "#01000000" : "transparent"
        visible: (root.embedded || root.hosting) && root.annotationProtected && root.gameFocused && root.joined &&
            !root.settingsOpen && (root.hosting ? root.laserActive || roomMarks.visibleMarks.length > 0 :
                root.laserActive || (preferences.inspectCards && roomMarks.cardSnapshots.length > 0) ||
                roomMarks.visibleMarks.length > 0)
        SpectateMarkLayer {
            anchors.fill: parent
            marks: roomMarks
            frameNow: root.viewFrame
            drawing: root.laserActive
            canInspect: root.watching && preferences.inspectCards && annotationSurface.visible &&
                !root.embeddedView.overControls
            cursor: Qt.point(root.gamePointer.x * width, root.gamePointer.y * height)
            videoRect: root.hosting ? Qt.rect(0, 0, width, height) :
                Qt.rect(root.embeddedView.x * width, root.embeddedView.y * height,
                        root.embeddedView.w * width, root.embeddedView.h * height)
        }
    }

    function requestRoom(asHost, requestedCode) {
        if (opening || hostReady || call.state !== CallController.Idle)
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
        discardOpening = false
        status = "正在连接房间…"
        const request = new XMLHttpRequest()
        if (!preferences.roomClientKey)
            preferences.roomClientKey = call.newSpectateClientKey()
        request.open("POST", roomApi + "/rooms" + (asHost ? "" : "/" + number + "/join"))
        request.setRequestHeader("Content-Type", "application/json")
        request.onreadystatechange = function() {
            if (request.readyState !== XMLHttpRequest.DONE)
                return
            requestTimer.stop()
            requestTimer.request = null
            opening = false
            const discard = root.discardOpening
            root.discardOpening = false
            if (request.status !== (asHost ? 201 : 200)) {
                status = discard ? "" : roomError(request)
                return
            }
            try {
                const reply = JSON.parse(request.responseText)
                if (typeof reply.link !== "string" || typeof reply.token !== "string" ||
                    (asHost && !validRoomCode(reply.code)))
                    throw new Error("invalid room response")
                roomCode = asHost ? reply.code : number
                roomToken = reply.token
                ownsRoomLease = asHost
                roomCount = reply.count
                roomLimit = reply.limit
                roomLeaseAt = Date.now()
                if (discard) {
                    closeRoom()
                    return
                }
                hosting = asHost
                status = ""
                if (asHost && embedded) {
                    hostReady = true
                    status = "正在启动游戏共享…"
                    pendingHostLink = reply.link
                    return
                }
                enterRoom(reply.link, asHost)
            } catch (error) {
                status = "房间服务返回了无效数据"
            }
        }
        requestTimer.request = request
        requestTimer.restart()
        request.send(JSON.stringify({ clientKey: preferences.roomClientKey, limit: preferences.roomLimit }))
    }

    function roomError(request) {
        let reason = ""
        try { reason = JSON.parse(request.responseText).error } catch (error) {}
        if (reason === "full") return "房间已满"
        if (reason === "removed") return "你已被房主移出房间"
        if (reason === "already_joined") return "此设备已在房间中，请稍后重试"
        if (request.status === 404) return "房间不存在或已结束"
        if (request.status === 426) return "请更新观战插件后再试"
        return "房间服务连接失败"
    }

    function updateRoomMembers(reply) {
        if (!Array.isArray(reply.peers)) return
        roomCount = reply.count
        roomLimit = reply.limit
        roomLeaseAt = Date.now()
        call.setSpectatePeers(reply.peers)
    }

    function pollRoom() {
        const peer = call.spectatePeerId()
        if (!roomToken || !peer || roomPoll || roomChange) return
        const request = new XMLHttpRequest()
        request.open("POST", roomApi + "/rooms/" + roomCode + "/session")
        request.setRequestHeader("Authorization", "Bearer " + roomToken)
        request.setRequestHeader("Content-Type", "application/json")
        roomPoll = request
        request.onreadystatechange = function() {
            if (request.readyState !== XMLHttpRequest.DONE || roomPoll !== request) return
            roomPoll = null
            if (request.status === 200) {
                updateRoomMembers(JSON.parse(request.responseText))
            } else if (request.status === 403 || request.status === 404) {
                call.leave()
                status = roomError(request)
            }
        }
        request.send(JSON.stringify({ peer }))
    }

    function changeRoom(method, suffix, body) {
        if (!ownsRoomLease || !roomToken || roomChange) return
        const poll = roomPoll
        roomPoll = null
        if (poll) poll.abort()
        const request = new XMLHttpRequest()
        request.open(method, roomApi + "/rooms/" + roomCode + suffix)
        request.setRequestHeader("Authorization", "Bearer " + roomToken)
        roomChange = request
        request.onreadystatechange = function() {
            if (request.readyState !== XMLHttpRequest.DONE || roomChange !== request) return
            roomChange = null
            if (request.status === 200) {
                updateRoomMembers(JSON.parse(request.responseText))
                status = ""
            } else {
                status = roomError(request)
            }
        }
        if (body) request.setRequestHeader("Content-Type", "application/json")
        request.send(body ? JSON.stringify(body) : undefined)
    }

    function setRoomLimit(next) {
        preferences.roomLimit = next
        if (ownsRoomLease) changeRoom("POST", "", { limit: next })
    }

    function enterRoom(link, asHost) {
        status = ""
        call.muted = true
        call.camera = false
        if (embedded) call.setEmbeddedOutputEnabled(!asHost)
        call.openSpectateRoom(link, asHost, true)
        pollRoom()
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
                updateToolbar(1000)
            }
        } else {
            status = "正在等待房主连接…"
            positionRoom()
        }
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
        case "toggleLaser": toggleLaser(); break
        case "practiceViewer": if (hosting) openPracticeViewer(Number(request.value) || 1); break
        case "practiceShow":
            if (practiceMode) {
                practiceShown = true
                raise()
                requestActivate()
            }
            break
        case "practiceReturn": if (practiceMode) returnFromPractice(); break
        case "practiceStop":
            if (practiceMode) {
                practiceExiting = true
                close()
            }
            break
        case "viewFrame":
            if (watching) {
                embeddedView = JSON.parse(request.value)
                embeddedViewAt = Date.now()
            }
            break
        case "visibleCards":
            if (hosting && call.sharing && roomMarks.ready) roomMarks.sendCards(JSON.parse(request.value))
            break
        case "host":
            if (nicknameSave.running) saveNickname()
            requestRoom(true)
            break
        case "focusToolbar": focusToolbar(); break
        case "focusSpeaker": focusSpeaker(); break
        case "copyPanel":
            if (root.hostControlsVisible || root.settingsOpen) ++root.panelCaptureRevision
            break
        case "startShare":
            if (hostReady) {
                const link = pendingHostLink
                pendingHostLink = ""
                hostReady = false
                enterRoom(link, true)
            }
            break
        case "join":
            if (nicknameSave.running) saveNickname()
            requestRoom(false, request.value)
            break
        case "leave":
            if (opening) discardOpening = true
            if (hostReady) {
                hostReady = false
                hosting = false
                pendingHostLink = ""
                closeRoom()
            }
            if (call.state !== CallController.Idle) call.leave()
            status = ""
            break
        case "name": saveNickname(request.value); break
        case "nameDraft": queueNickname(request.value); break
        case "openSettings": openSharedSettings(); break
        case "mic": call.muted = !call.muted; break
        case "camera": call.camera = !call.camera; break
        case "cameraPeer": call.setEmbeddedCamera(request.value); break
        case "chat":
            chatSent = request.value.trim().length > 0 && request.value.length <= 500 && call.say(request.value)
            ++chatReply
            break
        case "reading": call.chat.reading = request.value === "true"; break
        case "micDevice": call.microphoneDevice = request.value; break
        case "speakerDevice": call.speakerDevice = request.value; break
        case "cameraDevice": call.cameraDevice = request.value; break
        case "devices":
            call.listDevices()
            devicesListed = true
            break
        case "mirror": preferences.mirrorSelf = !preferences.mirrorSelf; break
        case "fps": preferences.showFps = !preferences.showFps; break
        case "gameVolume": call.shareVolume = Number(request.value); break
        case "folder": recordingFolder.open(); break
        case "update": checkUpdate(true); break
        case "applyUpdate":
            if (embedded && !overlayProtected && offeredVersion && offeredVersion !== stagedVersion &&
                    !updateChecking && !updateCheckAt)
                startOfferedUpdate()
            break
        case "recordFolder": call.showRecorded(); break
        case "record":
            if (call.recording.length) call.stopRecording()
            else if (root.watching) recordGame()
            break
        case "copyRoom": copyRoomCode(); break
        case "roomLimit": setRoomLimit(Number(request.value)); break
        case "recordVoice": preferences.recordRoomVoice = !preferences.recordRoomVoice; break
        case "recordSound": preferences.recordGameSound = !preferences.recordGameSound; break
        case "recordingFileType": preferences.recordingFileType = request.value; break
        case "close":
            if (nicknameSave.running) saveNickname()
            gameShutdown = true
            if (!opening && !hostReady && !pendingRoomClose && call.state === CallController.Idle) Qt.quit()
            else root.close()
            break
        }
    }

    function recordGame() {
        call.recordGameConfigured(preferences.recordingFolder, preferences.recordGameSound,
                                  Number(preferences.recordingResolution), preferences.recordingFileType,
                                  preferences.recordRoomVoice)
    }

    function openAuxiliarySettings(page) {
        returnToSettings = settingsOpen && settingsPage === "main"
        settingsPage = page
        settingsOpen = true
        positionRoom()
        Qt.callLater(function() { if (root.settingsOpen) root.requestActivate() })
    }

    function closeSettingsPage() {
        if (settingsPage === "update" && stopUpdateReminder.checked)
            preferences.skippedTestVersion = offeredVersion
        if (settingsPage !== "main" && returnToSettings) {
            settingsPage = "main"
            positionRoom()
        } else {
            settingsOpen = false
            settingsPage = "main"
        }
    }

    function checkUpdate(manual) {
        if (manual) manualUpdateCheck = true
        if (updateChecking) {
            if (manual) updateMessage = "正在检查测试版…"
            return
        }
        if (updateCheckAt) {
            manualUpdateCheck = false
            return
        }
        updateChecking = true
        if (manual) updateMessage = "正在检查测试版…"
        call.checkTestUpdate()
    }

    function startOfferedUpdate() {
        if (stopUpdateReminder.checked) preferences.skippedTestVersion = offeredVersion
        stopUpdateReminder.checked = false
        if (settingsPage === "update") {
            settingsPage = "update-progress"
            positionRoom()
        }
        updateCheckAt = Date.now() - 1
        if (call.launchTestUpdater()) {
            updateMessage = "正在下载 " + offeredVersion + "…"
        } else {
            updateCheckAt = 0
            updateMessage = "更新器无法启动，请稍后重试。"
        }
    }

    property bool manualUpdateCheck: false
    Timer {
        interval: 1000
        running: root.gameFocused && !root.practiceMode && !root.autoChecked
        onTriggered: {
            root.autoChecked = true
            if (!root.embedded || root.overlayProtected) root.checkUpdate(false)
        }
    }

    Connections {
        target: call
        function onTestUpdateChecked(result) {
            const manual = root.manualUpdateCheck
            root.manualUpdateCheck = false
            root.updateChecking = false
            const available = /^available\|(\d+\.\d+\.\d+-dev\.\d+)$/.exec(result)
            root.offeredVersion = available ? available[1] : ""
            if (!available) {
                if (manual) root.updateMessage = result
                return
            }
            if (root.offeredVersion === root.stagedVersion) {
                if (manual) root.updateMessage = root.stagedVersion + " 已下载，退出游戏后自动应用。"
                return
            }
            if (manual || (root.offeredVersion !== preferences.skippedTestVersion &&
                           !root.roomToken && root.settingsPage === "main")) {
                root.updateMessage = "发现新版本 " + root.offeredVersion
                if (!root.embedded || root.overlayProtected) {
                    stopUpdateReminder.checked = false
                    root.openAuxiliarySettings("update")
                }
            }
        }
    }

    Timer {
        interval: 250
        repeat: true
        running: root.updateCheckAt > 0
        onTriggered: {
            const status = call.testUpdateStatus(root.updateCheckAt)
            if (!status.length) return
            root.updateMessage = status
            if (status.startsWith("正在")) return
            const staged = /^(\d+\.\d+\.\d+-dev\.\d+) 已下载/.exec(status)
            if (staged) root.stagedVersion = staged[1]
            root.updateCheckAt = 0
        }
    }

    Component.onCompleted: if (embedded) call.setEmbeddedFrames(embeddedKey)
    Timer {
        running: root.embedded || root.practiceMode
        interval: 100
        repeat: true
        onTriggered: {
            for (const request of gameChannel.commands()) root.command(request)
            gameChannel.publish(JSON.stringify({
                status: root.status || call.notice, hosting: root.hosting && call.sharing,
                hostReady: root.hostReady,
                settingsOpen: root.settingsOpen, settingsProtected: root.overlayProtected,
                joining: root.opening || root.hostReady || call.state === CallController.Joining, joined: root.joined,
                name: call.name, roomCode: root.hosting ? "" : root.roomCode,
                muted: call.muted, microphoneLevel: call.microphoneLevel, camera: call.camera, volume: call.shareVolume,
                roomCount: root.roomCount, roomLimit: root.roomToken ? root.roomLimit : preferences.roomLimit,
                laserAvailable: root.laserAvailable, laserActive: root.laserActive,
                laserKeys: Array.from(root.laserKeyCodes),
                laserKey: Array.from(root.laserKeyCodes).map(root.laserKeyName).join(" + "),
                practiceShown: root.practiceMode && root.practiceShown, practiceSlot: root.practiceSlot,
                inspectionCards: roomMarks.cardSnapshots.length
                    ? roomMarks.cardSnapshots[roomMarks.cardSnapshots.length - 1].items.length : 0,
                inspectionVisible: root.practiceMode && !!pictureMarks.inspectedCard,
                companionPid: root.companionPid,
                members: call.embeddedMembers(), messages: call.embeddedMessages(), unread: call.chat.unread,
                chatReply: root.chatReply, chatSent: root.chatSent,
                mics: call.microphoneDevices, speakers: call.speakerDevices, cameras: call.cameraDevices,
                devicesListed: root.devicesListed,
                deviceFailures: call.deviceFailures,
                micId: call.microphoneDevice, speakerId: call.speakerDevice, cameraId: call.cameraDevice,
                mirror: preferences.mirrorSelf, showFps: preferences.showFps, recorded: call.recorded,
                recording: call.recording.length > 0, recordingFolder: preferences.recordingFolder.toString(),
                recordSound: preferences.recordGameSound, recordVoice: preferences.recordRoomVoice,
                updateMessage: root.updateMessage,
                updateAvailable: !root.overlayProtected && !!root.offeredVersion && !root.updateChecking &&
                                 !root.updateCheckAt && root.offeredVersion !== root.stagedVersion,
                copied: root.copied,
                recordFileType: preferences.recordingFileType, version: root.testVersion
            }))
        }
    }

    function closeRoom() {
        if (roomToken !== "") {
            const request = new XMLHttpRequest()
            request.open("DELETE", roomApi + "/rooms/" + roomCode + (ownsRoomLease ? "" : "/session"))
            request.setRequestHeader("Authorization", "Bearer " + roomToken)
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
        const poll = roomPoll
        const change = roomChange
        roomPoll = null
        roomChange = null
        if (poll) poll.abort()
        if (change) change.abort()
        roomToken = ""
        ownsRoomLease = false
        roomCount = 0
        roomCode = ""
    }

    Timer {
        interval: 1800
        repeat: true
        running: root.roomToken.length > 0
        onTriggered: {
            if (Date.now() - root.roomLeaseAt >= 30000) {
                if (call.state !== CallController.Idle) call.leave()
                else root.closeRoom()
                root.status = "房间连接已中断，请重新加入"
            } else root.pollRoom()
        }
    }

    function positionRoom() {
        if (settingsOpen) {
            panelWidth = Math.min(settingsPage === "main" ? 590 : 408, gameWidth)
            panelHeight = settingsPage === "main" ? 630 : Math.ceil(updatePanel.implicitHeight) + 76
        } else if (hosting) {
            panelWidth = collapsed ? Math.min(gameWidth, compactWidth) : expandedWidth
            panelHeight = collapsed ? 40 : 52 + controlsFlow.implicitHeight + (membersVisible ? 170 : 0)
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
        ++placementRevision
        if (chatVisible && hosting)
            Qt.callLater(function() { if (root.chatVisible) chatWindow.requestActivate() })
    }
    onMembersVisibleChanged: positionRoom()
    onSettingsOpenChanged: {
        if (!settingsOpen) laserCaptureArmed = false
        if (!settingsOpen && nicknameSave.running) saveNickname()
        positionRoom()
    }
    onToolbarShouldCollapseChanged: updateToolbar()
    onQuickPointerInsideChanged: quickChat.scheduleCollapse()
    onGameWidthChanged: if (hosting) positionRoom()
    onExpandedWidthChanged: if (hosting && !collapsed && !settingsOpen) positionRoom()
    onCollapsedChanged: if (hosting) {
        if (collapsed) hoveredCommand = null
        positionRoom()
        console.info("Spectate sharing toolbar collapsed", collapsed)
    }
    onToolbarPointerInsideChanged: {
        if (toolbarPointerInside && collapsed && hostControlsVisible && !settingsOpen)
            collapsed = false
    }
    onActiveChanged: if (hosting) {
        if (!active) toolbarKeyboard = false
    }

    function updateToolbar(initialDelay = 0) {
        if (toolbarShouldCollapse) {
            if (initialDelay > 0 || !toolbarTimer.running) {
                toolbarTimer.interval = initialDelay || 170
                toolbarTimer.restart()
            }
        } else {
            toolbarTimer.stop()
        }
    }

    function togglePanel() {
        collapsed = !collapsed
    }

    function openSharedSettings() {
        if (embedded && !overlayProtected) return
        settingsPage = "main"
        call.listDevices()
        devicesListed = true
        settingsName.text = call.name
        settingsOpen = true
        Qt.callLater(function() { if (root.settingsOpen) root.requestActivate() })
    }

    function queueNickname(value) {
        nicknameSave.draft = value
        nicknameSave.restart()
    }

    function saveNickname(value = nicknameSave.draft) {
        nicknameSave.stop()
        const name = value.trim()
        if (name.length && name !== call.name)
            call.name = name
    }

    function focusToolbar() {
        if (!hostControlsVisible) return
        toolbarKeyboard = true
        collapsed = false
        requestActivate()
        Qt.callLater(function() { shareEnd.forceActiveFocus(Qt.ShortcutFocusReason) })
    }

    function focusSpeaker() {
        if (!speakerDock.visible) return
        if (speakerDock.mode === "tab") speakerDock.mode = "summary"
        speakerDock.keyboardInUse = true
        speakerDock.requestActivate()
        Qt.callLater(function() {
            const control = speakerDock.showingCamera ? cameraMic : dockMic
            control.forceActiveFocus(Qt.ShortcutFocusReason)
        })
    }

    function panelCopied() {
        arrivalNotice = "面板截图已复制"
        noticeTimer.restart()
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

    function sendChat() {
        const text = chatDraft.trim()
        if (!text.length || chatDraft.length > 500) return
        if (call.say(text)) {
            chatDraft = ""
            chatError = ""
        } else {
            chatError = "消息未发送，请重试。"
        }
    }

    Binding {
        when: root.hosting || !root.embedded
        target: call.chat
        property: "reading"
        value: root.chatVisible && (root.hosting ? chatWindow.visible : root.active)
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
        if (gameShutdown || practiceMode) Qt.callLater(Qt.quit)
        else Qt.callLater(root.close)
    }

    onClosing: event => {
        if (practiceMode && !practiceExiting) {
            event.accepted = false
            returnFromPractice()
            return
        }
        if (nicknameSave.running) saveNickname()
        if (mayClose || (!quitting && !opening && !hostReady && !pendingRoomClose &&
                        call.state === CallController.Idle)) {
            if (practiceMode) Qt.callLater(Qt.quit)
            return
        }
        event.accepted = false
        if (quitting)
            return
        quitting = true
        if (opening && requestTimer.request)
            requestTimer.request.abort()
        if (hostReady) {
            hostReady = false
            pendingHostLink = ""
            closeRoom()
        }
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
        id: nicknameSave
        interval: 350
        property string draft
        onTriggered: root.saveNickname()
    }
    Timer {
        id: toolbarTimer
        interval: 170
        onTriggered: if (root.toolbarShouldCollapse) {
            root.membersVisible = false
            root.collapsed = true
        }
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
            root.standalonePictureReady = false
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
            root.standalonePictureReady = root.hasPicture && !root.stalled && picture.pictureSize.width > 0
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
            ? (root.hosting ? (speakerDock.showingCamera && speakerDock.showingSelf ? dockSelf : null)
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
            root.chatDraft = ""
            root.chatError = ""
            root.chatJump = ""
            root.settingsOpen = false
            speakerDock.fold()
            speakerDock.cameraPeer = ""
            speakerDock.cameraName = ""
            speakerDock.selfPinned = false
            selfPreviewTimer.stop()
            speakerDock.namesExpanded = false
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
                root.closeSettingsPage()
            else if (root.hosting && root.chatVisible)
                root.chatVisible = false
            else if (root.hosting && root.membersVisible)
                root.membersVisible = false
            else if (root.hosting && root.joined && !root.collapsed)
            {
                root.toolbarKeyboard = false
                root.togglePanel()
            }
            else if (call.state === CallController.Idle)
                root.close()
        }
    }
    Shortcut {
        sequence: "Alt+Shift+S"
        context: Qt.ApplicationShortcut
        enabled: root.hostControlsVisible
        onActivated: root.focusToolbar()
    }
    Shortcut {
        sequence: "Alt+Shift+D"
        context: Qt.ApplicationShortcut
        enabled: root.hostControlsVisible
        onActivated: root.focusSpeaker()
    }
    Shortcut {
        sequence: "Alt+Shift+P"
        context: Qt.ApplicationShortcut
        enabled: root.hostControlsVisible || root.settingsOpen
        onActivated: ++root.panelCaptureRevision
    }

    component GamePlate: Item {
        id: plate
        property color faceLight: "#46301e"
        property color faceDark: root.gameInk
        property bool lit: false
        property bool enamel: false
        property bool pressed: false
        property bool warmHover: false
        property real corner: 7
        property bool flushTop: false
        property bool flushBottom: false
        property bool flushRight: false
        property bool flushLeft: false
        function outline(inset) {
            const left = flushLeft ? 0 : inset
            const top = flushTop ? 0 : inset
            const right = Math.max(left, flushRight ? width : width - inset)
            const bottom = Math.max(top, flushBottom ? height : height - inset)
            const cut = Math.max(0, Math.min(corner, width / 2, height / 2) - inset)
            const tl = flushTop || flushLeft ? 0 : cut
            const tr = flushTop || flushRight ? 0 : cut
            const bl = flushLeft || flushBottom ? 0 : cut
            const br = flushRight || flushBottom ? 0 : cut
            return `M ${left + tl},${top} L ${right - tr},${top} ${right},${top + tr} `
                + `${right},${bottom - br} ${right - br},${bottom} ${left + bl},${bottom} `
                + `${left},${bottom - bl} ${left},${top + tl} Z`
        }
        Shape {
            anchors.fill: parent
            ShapePath {
                strokeWidth: -1
                fillRule: ShapePath.OddEvenFill
                fillGradient: LinearGradient {
                    y2: plate.height
                    GradientStop { position: 0; color: plate.lit ? "#fff1bb" : "#e8bb70" }
                    GradientStop { position: .20; color: plate.lit ? "#e2ad5f" : "#af793b" }
                    GradientStop { position: .57; color: "#845125" }
                    GradientStop { position: .81; color: "#ae7131" }
                    GradientStop { position: 1; color: plate.lit ? "#f8d695" : "#d6a057" }
                }
                PathSvg { path: plate.outline(0) + " " + plate.outline(2) }
            }
            ShapePath {
                strokeWidth: -1
                fillGradient: LinearGradient {
                    y1: 2
                    y2: plate.height - 2
                    GradientStop { position: 0; color: plate.enamel ? "#0b1725" : plate.faceLight }
                    GradientStop { position: 1; color: plate.enamel ? "#061826" : plate.faceDark }
                }
                PathSvg { path: plate.outline(2) }
            }
        }
        Shape {
            anchors.fill: parent
            visible: plate.enamel
            ShapePath {
                strokeWidth: -1
                fillGradient: LinearGradient {
                    y1: 4
                    y2: plate.height - 4
                    GradientStop { position: 0; color: plate.lit ? "#8deaff" : "#60c5ee" }
                    GradientStop { position: .12; color: plate.pressed ? "#195887" : "#2787c6" }
                    GradientStop { position: .48; color: plate.lit ? "#195d9b" : "#164e83" }
                    GradientStop { position: .74; color: plate.pressed ? "#185180" : "#1b76b2" }
                    GradientStop { position: .94; color: plate.lit ? "#63ecf8" : "#3bb9da" }
                    GradientStop { position: 1; color: "#74deec" }
                }
                PathSvg { path: plate.outline(4) }
            }
        }
        BorderImage {
            anchors.fill: parent
            anchors.margins: 3
            source: "art/hover-metal.png"
            border { left: 14; right: 14; top: 14; bottom: 14 }
            horizontalTileMode: BorderImage.Repeat
            verticalTileMode: BorderImage.Repeat
            opacity: plate.warmHover ? 1 : 0
            visible: opacity > 0
            Behavior on opacity {
                enabled: root.motionEnabled
                NumberAnimation { duration: 100; easing.type: Easing.OutQuad }
            }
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
        background: GamePlate {
            corner: 6
            lit: control.enabled && (control.hovered || control.visualFocus)
            enamel: control.highlighted && !control.destructive
            pressed: control.down
            warmHover: !enamel && control.enabled && control.hovered && !control.down
            faceLight: control.destructive ? "#753822" : "#46301e"
            faceDark: control.down ? "#1c120c" : control.destructive ? "#392017" : root.gameInk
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
        property bool showHint: false
        property real microphoneLevel: 0
        property int unread: 0
        highlighted: selected
        implicitWidth: compactIcon ? 40 : 56
        implicitHeight: compactIcon ? 40 : 48
        padding: compactIcon ? 0 : 5
        leftInset: 0
        rightInset: 0
        topInset: 0
        bottomInset: 0
        focusPolicy: Qt.TabFocus
        Accessible.name: text
        Accessible.description: text
        readonly property bool wantsToolbarHint: toolbarAction && showHint && enabled && visible && (hovered || visualFocus)
        onWantsToolbarHintChanged: if (wantsToolbarHint) root.hoveredCommand = shortcut
            else if (root.hoveredCommand === shortcut) root.hoveredCommand = null
        transform: Scale {
            origin.x: shortcut.width / 2
            origin.y: shortcut.height / 2
            xScale: shortcut.down ? .96 : 1
            yScale: xScale
            Behavior on xScale {
                enabled: root.motionEnabled
                NumberAnimation { duration: 90; easing.type: Easing.OutQuad }
            }
        }
        background: Item {
            GamePlate {
                anchors.fill: parent
                corner: 6
                lit: shortcut.visualFocus || shortcut.hovered
                enamel: shortcut.selected
                pressed: shortcut.down
                warmHover: !enamel && shortcut.enabled && shortcut.hovered && !shortcut.down
                faceLight: "#402b1c"
                faceDark: shortcut.down ? "#1b120d" : "#2b1b11"
                opacity: shortcut.enabled && (shortcut.selected || shortcut.visualFocus || shortcut.hovered) ? 1 : 0
                visible: opacity > 0
                Behavior on opacity {
                    enabled: root.motionEnabled
                    NumberAnimation { duration: 100; easing.type: Easing.OutQuad }
                }
            }
        }
        contentItem: Item {
          ColumnLayout {
            anchors.centerIn: parent
            spacing: 1
            Item {
                id: iconBox
                readonly property int size: shortcut.compactIcon ? 20 : 24
                Layout.preferredWidth: size
                Layout.preferredHeight: size
                Layout.alignment: Qt.AlignHCenter
                implicitWidth: size
                implicitHeight: size
                Rectangle {
                    id: micFill
                    visible: shortcut.glyph === "mic" && shortcut.microphoneLevel > 0
                    property real fillLevel: shortcut.microphoneLevel
                    x: iconBox.size * 9 / 24
                    y: iconBox.size * 2 / 24
                    width: iconBox.size * 6 / 24
                    height: iconBox.size * 13 / 24
                    radius: width / 2
                    Behavior on fillLevel {
                        enabled: root.motionEnabled
                        NumberAnimation { duration: 115; easing.type: Easing.OutQuad }
                    }
                    gradient: Gradient {
                        GradientStop { position: Math.max(0, 1 - micFill.fillLevel - .05); color: "transparent" }
                        GradientStop { position: 1 - micFill.fillLevel; color: "#76e9b0" }
                    }
                }
                IconImage {
                    anchors.centerIn: parent
                    width: iconBox.size
                    height: iconBox.size
                    source: Qt.resolvedUrl("icons/" + shortcut.glyph + ".svg")
                    color: !shortcut.enabled ? "#907c68" : shortcut.down ? "#d6984f"
                        : shortcut.hovered || shortcut.visualFocus ? "#fff0b2"
                        : shortcut.selected ? "#ffe8b8" : "#e7c497"
                    Behavior on color {
                        enabled: root.motionEnabled
                        ColorAnimation { duration: 100 }
                    }
                    sourceSize.width: shortcut.compactIcon ? 20 : 24
                    sourceSize.height: shortcut.compactIcon ? 20 : 24
                    rotation: shortcut.glyphRotation
                }
                Rectangle {
                    visible: shortcut.unread > 0
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.rightMargin: -8
                    anchors.topMargin: -7
                    radius: height / 2
                    height: 14
                    width: Math.max(14, unreadCount.implicitWidth + 6)
                    color: "#edd2a9"
                    Text {
                        id: unreadCount
                        anchors.centerIn: parent
                        text: shortcut.unread > 9 ? "9+" : shortcut.unread
                        color: "#332419"
                        font.pixelSize: 10
                        font.bold: true
                    }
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

    header: ToolBar {
        implicitHeight: root.hosting && !root.settingsOpen ? 40 : 44
        background: Item {}
        RowLayout {
            anchors.centerIn: parent
            width: parent.width - (root.collapsed ? 14 : 24)
            height: parent.height
            spacing: 7
            Label {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
                color: root.settingsOpen ? "#ffe2bb" : "#ffda96"
                font.pixelSize: root.settingsOpen ? 27 : root.hosting ? 13 : 17
                font.bold: true
                text: root.settingsOpen ? (root.settingsPage === "main" ? "观战设置" : "观战更新")
                    : root.hosting && root.joined
                    ? roster.count + " 人观看" +
                        (root.collapsed && call.recording.length ? "\n录制 " + call.recordingTime + " 秒" : "")
                    : root.practiceMode ? "虚拟观众 " + root.practiceSlot + " · " + root.practiceRoom
                    : root.joined ? "观战 · " + root.roomCode : "观战"
                DragHandler {
                    target: null
                    enabled: !root.hosting && !root.practiceMode
                    onActiveChanged: if (active) root.startSystemMove()
                }
            }
            Label {
                visible: !root.collapsed && !root.settingsOpen && call.recording.length > 0
                text: "录制 " + call.recordingTime + " 秒"
                color: "#ff8d76"
            }
            RoomIcon {
                visible: !root.hosting && !root.settingsOpen
                glyph: "settings"
                compactIcon: true
                text: "设置"
                onClicked: root.openSharedSettings()
            }
            SpectateButton {
                id: shareEnd
                visible: !root.settingsOpen && (root.practiceMode || call.state !== CallController.Idle)
                text: root.practiceMode ? "切回房主" : root.hosting ? "结束共享" : "离开房间"
                destructive: !root.practiceMode
                Layout.alignment: Qt.AlignVCenter
                leftPadding: root.collapsed ? 8 : 12
                rightPadding: leftPadding
                onClicked: {
                    if (root.practiceMode) root.returnFromPractice()
                    else call.leave()
                }
            }
            RoomIcon {
                visible: !root.practiceMode && !root.settingsOpen && call.state === CallController.Idle
                glyph: "x"
                compactIcon: true
                text: "关闭"
                onClicked: root.close()
            }
            SpectateButton {
                visible: root.settingsOpen && root.settingsPage !== "update"
                text: "返回"
                onClicked: root.closeSettingsPage()
            }
        }
    }

    background: GamePlate {
        corner: root.settingsOpen ? 13 : 8
        flushTop: root.hosting && !root.settingsOpen
        faceLight: root.settingsOpen ? "#c9252528" : "#352418"
        faceDark: root.settingsOpen ? "#d31c1b1e" : root.gameInk
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: root.hosting ? 6 : 12
        visible: !root.settingsOpen
        spacing: 7
        clip: true

        Label {
            visible: !root.hosting && root.toolbarNotice.length > 0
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
            visible: !root.practiceMode && call.state === CallController.Idle
            Layout.fillWidth: true
            Label { text: "你的昵称" }
            TextField {
                Layout.fillWidth: true
                text: call.name
                maximumLength: 32
                placeholderText: "输入昵称"
                onEditingFinished: root.saveNickname(text)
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
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                Layout.topMargin: 8
                RoomLimitPicker { live: false }
                SpectateButton {
                    Layout.preferredHeight: 40
                    text: "创建房间"
                    highlighted: true
                    enabled: !root.opening
                    onClicked: root.requestRoom(true)
                }
            }
            Item { Layout.fillHeight: true }
        }

        RowLayout {
            visible: root.joined && !root.collapsed && !root.hosting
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
            RoomIcon {
                glyph: "users"
                text: "成员 · " + root.roomCount + " / " + root.roomLimit
                caption: "成员 " + root.roomCount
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
                visible: !root.embedded
                glyph: "laser"
                text: "激光笔"
                enabled: root.laserAvailable
                selected: root.laserActive
                onClicked: root.toggleLaser()
            }
        }

        Flickable {
            id: controlsFlow
            visible: root.hosting && root.joined && (!root.collapsed || opacity > 0)
            enabled: !root.collapsed
            opacity: root.collapsed ? 0 : 1
            Layout.fillWidth: true
            implicitHeight: hostCommands.implicitHeight
            clip: true
            flickableDirection: Flickable.HorizontalFlick
            boundsBehavior: Flickable.StopAtBounds
            interactive: contentWidth > width
            contentWidth: hostCommands.width
            contentHeight: height
            Behavior on opacity {
                enabled: root.motionEnabled
                NumberAnimation { duration: 125; easing.type: Easing.OutQuad }
            }
            onImplicitHeightChanged: if (root.hosting && !root.settingsOpen) root.positionRoom()
            RowLayout {
                id: hostCommands
                width: implicitWidth
                height: implicitHeight
                spacing: 6
                RowLayout {
                    spacing: 4
                    Label {
                        text: root.roomCode
                        color: "#f6d4a1"
                        font.bold: true
                        font.pixelSize: 14
                    }
                    RoomIcon {
                        glyph: root.copied ? "check" : "copy"
                        text: root.copied ? "已复制" : "复制房间号"
                        compactIcon: true
                        toolbarAction: true
                        onClicked: root.copyRoomCode()
                    }
                }
                RoomActions {}
                RoomIcon {
                    visible: root.annotationProtected
                    glyph: "laser"
                    text: "激光笔"
                    compactIcon: true
                    toolbarAction: true
                    showHint: true
                    enabled: root.laserAvailable
                    selected: root.laserActive
                    onClicked: root.toggleLaser()
                }
                RoomIcon {
                    glyph: "users"
                    text: "成员 " + root.roomCount + " / " + root.roomLimit
                    compactIcon: true
                    toolbarAction: true
                    selected: root.membersVisible
                    onClicked: root.membersVisible = !root.membersVisible
                }
                RoomIcon {
                    glyph: "message-square"
                    text: "聊天"
                    unread: call.chat.unread
                    compactIcon: true
                    toolbarAction: true
                    showHint: true
                    selected: root.chatVisible
                    enabled: root.chatProtected
                    onClicked: root.chatVisible = !root.chatVisible
                }
                RoomIcon {
                    glyph: "settings"
                    text: "设置"
                    compactIcon: true
                    toolbarAction: true
                    showHint: true
                    onClicked: root.openSharedSettings()
                }
            }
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
                HoverHandler { id: pictureHover; enabled: !root.embedded && !root.laserActive }
                SpectateMarkLayer {
                    id: pictureMarks
                    anchors.fill: parent
                    visible: !root.embedded
                    marks: roomMarks
                    frameNow: root.viewFrame
                    drawing: root.laserActive
                    canInspect: preferences.inspectCards && pictureHover.hovered && root.watching
                    cursor: pictureHover.point.position
                    videoRect: {
                        const size = picture.pictureSize
                        if (!size.width || !size.height) return Qt.rect(0, 0, 0, 0)
                        const factor = Math.min(width / size.width, height / size.height)
                        const w = size.width * factor, h = size.height * factor
                        return Qt.rect((width - w) / 2, (height - h) / 2, w, h)
                    }
                }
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

                RowLayout {
                    visible: root.membersVisible
                    Layout.fillWidth: true
                    Label {
                        visible: !root.hosting
                        text: "成员 " + root.roomCount + " / " + root.roomLimit
                        color: root.settingsInk
                    }
                    RoomLimitPicker { visible: root.hosting; live: true }
                    Item { Layout.fillWidth: true }
                    SpectateButton {
                        visible: root.hosting && roomMarks.ready
                        text: "观众标记 " + (roomMarks.guestsEnabled ? "开" : "关")
                        implicitHeight: 30
                        onClicked: roomMarks.changePolicy(!roomMarks.guestsEnabled)
                    }
                }

                ListView {
                    visible: root.membersVisible
                    model: call.members
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(contentHeight, 115)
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
                        RoomIcon {
                            visible: root.hosting
                            compactIcon: true
                            glyph: "ellipsis"
                            text: "管理 " + (name || peer)
                            onClicked: memberActions.open()
                            Menu {
                                id: memberActions
                                x: parent.width - width
                                y: -height
                                MenuItem {
                                    text: "移出房间"
                                    onTriggered: root.changeRoom("DELETE", "/members/" + peerId)
                                }
                            }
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

    Window {
        id: toolbarHint
        objectName: "spectateToolbarHint"
        flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowTransparentForInput | Qt.WindowDoesNotAcceptFocus
        color: "transparent"
        width: toolbarHintText.implicitWidth
        height: toolbarHintText.implicitHeight
        visible: root.toolbarHintProtected && root.hostControlsVisible && !root.settingsOpen && !root.collapsed &&
            root.toolbarEngaged && !!root.hoveredCommand && armedFor === root.hoveredCommand
        property Item armedFor: null
        onVisibleChanged: ++root.placementRevision
        Connections {
            target: root
            function onHoveredCommandChanged() {
                toolbarHint.armedFor = null
                if (root.hoveredCommand) hintDelay.restart()
                else hintDelay.stop()
            }
        }
        Timer {
            id: hintDelay
            interval: 430
            onTriggered: toolbarHint.armedFor = root.hoveredCommand
        }
        Label {
            id: toolbarHintText
            anchors.centerIn: parent
            text: root.hoveredCommand ? root.hoveredCommand.text : ""
            padding: 7
            color: "#ffebcc"
            background: GamePlate { corner: 4 }
        }
    }

    component RoomActions: RowLayout {
        spacing: 2
        RoomIcon {
            glyph: call.muted ? "mic-off" : "mic"
            text: call.muted ? "打开麦克风" : "关闭麦克风"
            compactIcon: true
            toolbarAction: root.hosting
            microphoneLevel: call.muted ? 0 : call.microphoneLevel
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
                {
                    speakerDock.selfPinned = true
                    speakerDock.mode = "camera"
                    selfPreviewTimer.restart()
                }
                else if (root.hosting) speakerDock.selfPinned = false
            }
        }
        Rectangle {
            visible: root.hosting
            Layout.preferredWidth: 1
            Layout.preferredHeight: 22
            Layout.leftMargin: 4
            Layout.rightMargin: 4
            color: "#805a38"
        }
        RoomIcon {
            glyph: call.recording.length ? "square" : "circle-dot"
            text: call.recording.length ? "停止录制 · " + call.recordingTime + " 秒" : "开始录制"
            compactIcon: true
            toolbarAction: root.hosting
            selected: call.recording.length > 0
            enabled: !!call.recording.length || call.sharing || !!picture.pictureSize.width
            onClicked: call.recording.length ? call.stopRecording()
                : root.recordGame()
        }
        RoomIcon {
            visible: root.hosting
            glyph: call.gameSound ? "volume-2" : "volume-x"
            text: call.gameSound ? "关闭游戏声音共享" : "共享游戏声音"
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
        function focusMessage() { message.forceActiveFocus() }
        function showMessage() {
            const target = root.chatJump ? call.chat.rowForKey(root.chatJump) : -1
            if (target >= 0) {
                history.positionViewAtIndex(target, ListView.Center)
            } else {
                history.positionViewAtEnd()
            }
        }

        ListView {
            id: history
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: call.chat
            spacing: 8
            property bool follow: true
            onContentYChanged: if (moving || historyScroll.pressed) follow = atYEnd
            onMovementEnded: follow = atYEnd
            onCountChanged: if (follow) Qt.callLater(positionViewAtEnd)
            onVisibleChanged: if (visible) Qt.callLater(chatBody.showMessage)
            delegate: Column {
                id: chatRow
                required property var model
                required property string name
                required property string peer
                required property bool mine
                required property string messageKey
                width: ListView.view.width - 6
                spacing: 4
                Label {
                    width: parent.width
                    horizontalAlignment: chatRow.mine ? Text.AlignRight : Text.AlignLeft
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                    color: "#ddbd95"
                    text: (chatRow.mine ? "你" : chatRow.name || chatRow.peer) + "  " + chatRow.model.time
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
                        color: chatRow.messageKey === root.chatJump ? "#765130" : chatRow.mine ? "#604125" : "#3b2a21"
                    }
                }
            }
            ScrollBar.vertical: ScrollBar { id: historyScroll }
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
        Label {
            visible: !!root.chatError || root.chatDraft.length >= 450
            text: root.chatError || root.chatDraft.length + " / 500 字"
            color: root.chatError || root.chatDraft.length > 500 ? "#ffc098" : "#ddbd95"
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            TextField {
                id: message
                Layout.fillWidth: true
                text: root.chatDraft
                placeholderText: "输入房间消息"
                Accessible.name: "房间消息"
                onTextEdited: { root.chatDraft = text; root.chatError = "" }
                onAccepted: root.sendChat()
            }
            RoomIcon {
                glyph: "send"
                text: "发送消息"
                compactIcon: true
                enabled: !!root.chatDraft.trim() && root.chatDraft.length <= 500
                onClicked: root.sendChat()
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
        onClosing: {
            root.chatVisible = false
            root.chatJump = ""
        }
        Shortcut { sequence: "Esc"; onActivated: root.chatVisible = false }

        GamePlate {
            anchors.fill: parent
            corner: 12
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

    component PanelGrip: MouseArea {
        id: grip
        required property point dockPoint
        required property Window panelWindow
        required property bool revealed
        signal moved(point next)
        implicitWidth: 24
        implicitHeight: 36
        hoverEnabled: true
        cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
        preventStealing: true
        Accessible.name: "拖动面板"
        property point originPointer
        property point originDock
        onPressed: mouse => {
            originPointer = mapToGlobal(mouse.x, mouse.y)
            originDock = dockPoint
        }
        onPositionChanged: mouse => {
            if (!pressed) return
            const pointer = mapToGlobal(mouse.x, mouse.y)
            const area = root.placementArea
            const horizontalTravel = Math.max(1, area.width - panelWindow.width)
            const verticalTravel = Math.max(1, area.height - panelWindow.height)
            moved(Qt.point(Math.max(0, Math.min(1, originDock.x + (pointer.x - originPointer.x) / horizontalTravel)),
                           Math.max(0, Math.min(1, originDock.y + (pointer.y - originPointer.y) / verticalTravel))))
        }
        function snap() { moved(Qt.point(dockPoint.x < .5 ? 0 : 1, dockPoint.y)) }
        onReleased: Qt.callLater(grip.snap)
        onCanceled: Qt.callLater(grip.snap)
        Grid {
            anchors.centerIn: parent
            columns: 2
            spacing: 3
            opacity: grip.revealed || grip.pressed ? 1 : 0
            visible: opacity > 0
            Behavior on opacity {
                enabled: root.motionEnabled
                NumberAnimation { duration: 110; easing.type: Easing.OutQuad }
            }
            Repeater {
                model: 6
                Rectangle {
                    width: 2
                    height: 2
                    radius: 1
                    color: grip.containsMouse || grip.pressed ? "#ffda96" : "#ac8451"
                }
            }
        }
    }

    Window {
        id: quickChat
        objectName: "spectateQuickChat"
        property bool expanded: false
        property bool dragging: quickGrip.pressed
        property point dockPoint: preferences.quickChatPosition
        readonly property bool onRight: preferences.quickChatPosition.x >= .5
        Behavior on dockPoint {
            enabled: root.motionEnabled && !quickChat.dragging
            PropertyAnimation { duration: 155; easing.type: Easing.OutCubic }
        }
        onDockPointChanged: ++root.placementRevision
        onDraggingChanged: scheduleCollapse()
        readonly property bool showingMessage: previews.count > 0
        flags: Qt.Tool | Qt.FramelessWindowHint
        visible: root.hostControlsVisible && root.quickChatProtected
        width: Math.min(root.gameWidth, expanded ? 280 : quickContent.implicitWidth)
        height: quickContent.implicitHeight
        color: "transparent"
        title: "弹幕"
        Material.theme: Material.Dark
        Material.accent: "#d5a355"
        Material.foreground: "#f4dec1"

        function reset() {
            expanded = false
            previews.clear()
            recentMessage.stop()
        }
        function scheduleCollapse() {
            if (expanded && !root.quickPointerInside && !dragging) {
                if (!quickIdle.running) quickIdle.start()
            } else quickIdle.stop()
        }
        onExpandedChanged: scheduleCollapse()
        Timer {
            id: quickIdle
            interval: 680
            onTriggered: if (!root.quickPointerInside && !quickChat.dragging) quickChat.expanded = false
        }

        Connections {
            target: call.chat
            function onMessageAdded(name, text, key, mine) {
                if (!root.hosting)
                    return
                if (previews.count === 3) previews.remove(0)
                previews.append({ sender: mine ? (call.name || "我") : name, previewText: text.replace(/\s+/g, " ").trim(),
                                  previewKey: key, until: Date.now() + 5000 })
                recentMessage.start()
            }
        }
        ListModel { id: previews }
        Timer {
            id: recentMessage
            interval: 250
            repeat: true
            onTriggered: {
                while (previews.count && previews.get(0).until <= Date.now()) previews.remove(0)
                if (!previews.count) stop()
            }
        }
        Shortcut {
            sequence: "Esc"
            enabled: quickChat.expanded
            onActivated: quickChat.expanded = false
        }
        ColumnLayout {
            id: quickContent
            anchors.fill: parent
            spacing: 5
            clip: true
            Repeater {
                model: quickChat.showingMessage ? previews : null
                delegate: Button {
                    required property string sender
                    required property string previewText
                    required property string previewKey
                    Layout.alignment: quickChat.onRight ? Qt.AlignRight : Qt.AlignLeft
                    Layout.minimumWidth: 0
                    Layout.preferredWidth: Math.min(280, root.gameWidth,
                        Math.min(86, senderMeasure.advanceWidth) + bodyMeasure.advanceWidth + leftPadding + rightPadding + 7)
                    padding: 8
                    Accessible.name: sender + "：" + previewText
                    TextMetrics { id: senderMeasure; font: senderLabel.font; text: senderLabel.text }
                    TextMetrics { id: bodyMeasure; font: bodyLabel.font; text: bodyLabel.text }
                    background: GamePlate {
                        corner: 7
                        flushLeft: quickChat.dockPoint.x === 0
                        flushRight: quickChat.dockPoint.x === 1
                        faceLight: root.gameField
                        lit: parent.visualFocus || parent.hovered
                    }
                    contentItem: RowLayout {
                        spacing: 7
                        Label {
                            id: senderLabel
                            Layout.maximumWidth: 86
                            Layout.alignment: Qt.AlignVCenter
                            text: sender + "："
                            color: root.gameGold
                            font.pixelSize: 12
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                        }
                        Label {
                            id: bodyLabel
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.alignment: Qt.AlignVCenter
                            text: previewText
                            textFormat: Text.PlainText
                            maximumLineCount: 2
                            wrapMode: Text.Wrap
                            elide: Text.ElideRight
                        }
                    }
                    onClicked: {
                        root.chatJump = previewKey
                        root.chatVisible = true
                        Qt.callLater(hostChat.showMessage)
                    }
                }
            }
            Item {
                Layout.alignment: quickChat.onRight ? Qt.AlignRight : Qt.AlignLeft
                Layout.preferredWidth: quickDisclosure.implicitWidth
                Layout.preferredHeight: quickDisclosure.implicitHeight
                GamePlate {
                    anchors.fill: parent
                    corner: 6
                    flushLeft: quickChat.dockPoint.x === 0
                    flushRight: quickChat.dockPoint.x === 1
                    flushBottom: !quickChat.expanded && quickChat.dockPoint.y === 1
                    lit: disclosure.visualFocus
                    faceLight: disclosure.hovered ? root.gameHover : root.gameField
                }
                RowLayout {
                    id: quickDisclosure
                    anchors.fill: parent
                    spacing: 0
                    layoutDirection: quickChat.onRight ? Qt.RightToLeft : Qt.LeftToRight
                    PanelGrip {
                        id: quickGrip
                        Layout.fillHeight: true
                        dockPoint: quickChat.dockPoint
                        panelWindow: quickChat
                        revealed: root.quickPointerInside
                        onMoved: next => preferences.quickChatPosition = next
                    }
                    SpectateButton {
                        id: disclosure
                        Layout.preferredWidth: quickChat.expanded || root.quickPointerInside || visualFocus ? 113 : 32
                        Layout.preferredHeight: 36
                        padding: 0
                        text: quickChat.expanded ? "收起弹幕" : "展开弹幕"
                        Accessible.name: text
                        background: Item {}
                        contentItem: Item {
                            Row {
                                anchors.centerIn: parent
                                spacing: 4
                                IconImage {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 16
                                    height: 16
                                    source: Qt.resolvedUrl("icons/chevron.svg")
                                    sourceSize.width: 16
                                    sourceSize.height: 16
                                    rotation: (quickChat.expanded ? 90 : -90) * (quickChat.onRight ? -1 : 1)
                                    color: disclosure.hovered ? "#fff0b2" : "#eed0a2"
                                }
                                Label {
                                    anchors.verticalCenter: parent.verticalCenter
                                    visible: disclosure.width > 40
                                    text: disclosure.text
                                }
                            }
                        }
                        onClicked: {
                            quickChat.expanded = !quickChat.expanded
                            if (quickChat.expanded) {
                                quickChat.requestActivate()
                                Qt.callLater(function() { if (quickChat.expanded) draft.forceActiveFocus() })
                            }
                        }
                    }
                }
            }
            Label {
                visible: quickChat.expanded && (!!root.chatError || root.chatDraft.length >= 450)
                text: root.chatError || root.chatDraft.length + " / 500 字"
                color: root.chatError || root.chatDraft.length > 500 ? "#ffc098" : "#ddbd95"
            }
            RowLayout {
                visible: quickChat.expanded
                Layout.fillWidth: true
                spacing: 4
                opacity: quickChat.expanded ? 1 : 0
                Behavior on opacity {
                    enabled: root.motionEnabled
                    NumberAnimation { duration: 115; easing.type: Easing.OutQuad }
                }
                TextField {
                    id: draft
                    Layout.fillWidth: true
                    Layout.preferredHeight: 40
                    font.family: root.font.family
                    font.pixelSize: 15
                    verticalAlignment: Text.AlignVCenter
                    topPadding: 0
                    bottomPadding: 0
                    leftPadding: 12
                    rightPadding: 10
                    topInset: 0
                    bottomInset: 0
                    leftInset: 0
                    rightInset: 0
                    clip: true
                    text: root.chatDraft
                    placeholderText: activeFocus ? "" : "说点什么…"
                    Accessible.name: "快捷房间消息"
                    onTextEdited: { root.chatDraft = text; root.chatError = "" }
                    onAccepted: root.sendChat()
                    background: Rectangle {
                        radius: 7
                        topLeftRadius: 0
                        bottomLeftRadius: 0
                        bottomRightRadius: 0
                        color: draft.activeFocus ? root.gameInk : draft.hovered ? root.gameHover : root.gameField
                        border.color: draft.activeFocus ? root.gameGold : root.gameEdge
                    }
                }
                RoomIcon {
                    glyph: "send"
                    text: "发送消息"
                    compactIcon: true
                    Layout.alignment: Qt.AlignVCenter
                    Layout.preferredWidth: 40
                    Layout.preferredHeight: 40
                    padding: 0
                    opacity: root.quickPointerInside || draft.activeFocus || visualFocus ? 1 : 0
                    enabled: opacity > 0 && !!root.chatDraft.trim() && root.chatDraft.length <= 500
                    background: Rectangle { radius: 9; color: "#f039291f" }
                    onClicked: root.sendChat()
                }
            }
        }
    }

    Window {
        id: toastWindow
        objectName: "spectateCopyToast"
        flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowDoesNotAcceptFocus | Qt.WindowTransparentForInput
        property string note: root.copied ? "房间号已复制" : root.toolbarNotice
        visible: root.hostControlsVisible && root.toastProtected && (note.length > 0 || toast.opacity > 0)
        width: root.copied ? 154 : Math.min(root.gameWidth, Math.max(154, toastText.implicitWidth + 30))
        onWidthChanged: ++root.placementRevision
        height: 42
        color: "transparent"
        title: "房间号已复制"
        Rectangle {
            id: toast
            anchors.fill: parent
            radius: 10
            color: "#f52c211a"
            border.color: "#ac8451"
            opacity: toastWindow.note.length > 0 ? 1 : 0
            Behavior on opacity {
                enabled: root.motionEnabled
                NumberAnimation { duration: 125; easing.type: Easing.OutCubic }
            }
            Row {
                anchors.centerIn: parent
                spacing: 8
                IconImage {
                    visible: root.copied
                    source: Qt.resolvedUrl("icons/check.svg")
                    sourceSize.width: 17
                    sourceSize.height: 17
                    color: "#a4deaf"
                }
                Text {
                    id: toastText
                    text: toastWindow.note
                    width: Math.min(implicitWidth, root.gameWidth - 30)
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                    color: "#fff0d7"
                    font.pixelSize: 14
                }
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
    }

    Timer {
        id: selfPreviewTimer
        interval: 5000
        onTriggered: speakerDock.selfPinned = false
    }

    Window {
        id: speakerDock
        objectName: "spectateSpeakerDock"
        property string mode: "tab"
        property string cameraPeer: ""
        property string cameraName: ""
        property bool selfPinned: false
        property bool namesExpanded: false
        property bool keyboardInUse: false
        property point dockPoint: preferences.speakerPosition
        readonly property bool onRight: preferences.speakerPosition.x >= .5
        Behavior on dockPoint {
            enabled: root.motionEnabled && !speakerDock.dragging
            PropertyAnimation { duration: 155; easing.type: Easing.OutCubic }
        }
        readonly property bool dragging: compactDockGrip.pressed || expandedDockGrip.pressed || cameraGrip.pressed
        onDockPointChanged: ++root.placementRevision
        property real cameraWidth: 264
        property int remoteFrames: 0
        property real remoteLastFrame: 0
        readonly property bool showingCamera: visible && mode === "camera"
        readonly property bool showingSelf: selfPinned || !cameraPeer
        readonly property bool toolsVisible: mode !== "tab" && (root.speakerPointerInside || (keyboardInUse && active))
        readonly property real cameraDisplayWidth: Math.min(root.gameWidth, cameraWidth)
        property var activeNames: call.speaking && !call.muted
            ? ["你"].concat(root.speakerNames) : root.speakerNames
        flags: Qt.Tool | Qt.FramelessWindowHint
        visible: root.hostControlsVisible && root.speakerProtected
        width: mode === "tab" ? 56 : mode === "camera" ? cameraDisplayWidth : Math.min(root.gameWidth, 254)
        height: mode === "tab" ? 40 : (showingCamera ? 42 + Math.round(cameraDisplayWidth * 9 / 16)
            : 42) + (namesExpanded && !showingCamera ? 96 : 0)
        onWidthChanged: ++root.placementRevision
        onActiveChanged: if (!active) keyboardInUse = false
        color: "transparent"
        Material.theme: Material.Dark
        Material.accent: "#d5a355"
        Material.foreground: "#f4dec1"
        title: "观战通话"
        function resizeCamera(next) {
            cameraWidth = Math.max(Math.min(184, root.gameWidth), Math.min(460, root.gameWidth, next))
        }
        function fold() {
            namesExpanded = false
            mode = "tab"
        }

        GamePlate {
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
            PanelGrip {
                id: compactDockGrip
                Layout.preferredWidth: 20
                Layout.fillHeight: true
                dockPoint: speakerDock.dockPoint
                panelWindow: speakerDock
                revealed: root.speakerPointerInside
                onMoved: next => preferences.speakerPosition = next
            }
            RoomIcon {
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
                PanelGrip {
                    id: expandedDockGrip
                    dockPoint: speakerDock.dockPoint
                    panelWindow: speakerDock
                    revealed: root.speakerPointerInside
                    onMoved: next => preferences.speakerPosition = next
                }
                RoomIcon {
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
                RoomIcon {
                    visible: !speakerDock.showingCamera && (speakerDock.activeNames.length > 1 || speakerDock.namesExpanded)
                    glyph: "users"
                    text: "发言者（" + speakerDock.activeNames.length + "）"
                    compactIcon: true
                    selected: speakerDock.namesExpanded
                    onClicked: speakerDock.namesExpanded = !speakerDock.namesExpanded
                }
                RoomIcon {
                    glyph: speakerDock.showingCamera ? "minimize" : "maximize"
                    text: speakerDock.showingCamera ? "仅显示发言" : "展开摄像头画面"
                    compactIcon: true
                    onClicked: speakerDock.mode = speakerDock.showingCamera ? "summary" : "camera"
                }
                RoomIcon {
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
                color: root.gameField
                clip: true
                VideoView {
                    id: dockSelf
                    anchors.fill: parent
                    visible: speakerDock.showingSelf && call.camera
                    onVisibleChanged: if (!visible) clear()
                    transform: Scale {
                        origin.x: dockSelf.width / 2
                        xScale: preferences.mirrorSelf ? -1 : 1
                    }
                }
                VideoView {
                    id: dockRemote
                    anchors.fill: parent
                    visible: !speakerDock.showingSelf
                    property string attachedPeer: ""
                    readonly property string targetPeer: speakerDock.showingCamera && !speakerDock.showingSelf ? speakerDock.cameraPeer : ""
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
                    visible: speakerDock.showingSelf ? !dockSelf.pictureSize.width : !dockRemote.pictureSize.width || stale
                    padding: 6
                    color: "#d4b99c"
                    background: Rectangle { radius: 5; color: "#e6271b14" }
                    text: speakerDock.showingSelf ? (call.camera ? "正在开启摄像头…" : "暂无摄像头画面")
                        : stale ? (dockRemote.pictureSize.width ? "摄像头画面停滞" : "摄像头暂无画面")
                        : "正在连接摄像头…"
                }
                IconImage {
                    visible: speakerDock.showingSelf && !call.camera
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: dockStatus.top
                    anchors.bottomMargin: 5
                    width: 25
                    height: 25
                    source: Qt.resolvedUrl("icons/video-off.svg")
                    color: root.gameGold
                }
                Label {
                    anchors.left: parent.left
                    anchors.top: parent.top
                    anchors.margins: 6
                    width: Math.min(implicitWidth, parent.width - 12)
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
                        enabled: root.motionEnabled
                        NumberAnimation { duration: 115; easing.type: Easing.OutQuad }
                    }
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 27
                        anchors.rightMargin: 3
                        spacing: 0
                        RoomIcon {
                            id: cameraMic
                            glyph: call.muted ? "mic-off" : "mic"
                            text: call.muted ? "打开麦克风" : "关闭麦克风"
                            compactIcon: true
                            microphoneLevel: call.muted ? 0 : call.microphoneLevel
                            onClicked: call.muted = !call.muted
                        }
                        RoomIcon {
                            glyph: call.camera ? "video" : "video-off"
                            text: call.camera ? "关闭摄像头" : "打开摄像头"
                            compactIcon: true
                            onClicked: {
                                call.camera = !call.camera
                                speakerDock.selfPinned = call.camera
                                if (call.camera) selfPreviewTimer.restart()
                            }
                        }
                        RoomIcon {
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
                        source: Qt.resolvedUrl("icons/resize-diagonal.svg")
                        mirror: speakerDock.onRight
                        color: cameraGrip.containsMouse || cameraGrip.pressed ? "#fff2bc" : root.gameGold
                    }
                }
            }
        }
    }

    FolderDialog {
        id: recordingFolder
        title: "选择录制保存目录"
        onAccepted: preferences.recordingFolder = selectedFolder
    }

    component SettingsPicker: ComboBox {
        id: picker
        required property var choices
        required property string selected
        property string defaultChoice: choices.length ? choices[0].id : ""
        property bool quiet: false
        property int minimumMenuWidth: 0
        readonly property int optionHeight: quiet ? 30 : 36
        signal chosen(string deviceId)
        model: choices
        textRole: "name"
        valueRole: "id"
        currentValue: choices.some(choice => choice.id === selected) ? selected : defaultChoice
        implicitHeight: quiet ? 32 : 40
        leftPadding: quiet ? 4 : 11
        rightPadding: quiet ? 23 : 35
        font.family: "Microsoft YaHei UI"
        font.pixelSize: 15
        font.weight: quiet ? Font.Medium : Font.Bold
        contentItem: Text {
            text: picker.displayText
            color: !picker.enabled ? "#9d8b77" : picker.quiet ? root.settingsInk : "#ffdbad"
            font: picker.font
            style: picker.quiet ? Text.Normal : Text.Outline
            styleColor: "#4b2310"
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
        background: Item {
            GamePlate {
                anchors.fill: parent
                visible: !picker.quiet
                corner: 6
                lit: picker.hovered || picker.visualFocus || picker.popup.visible
                faceLight: picker.hovered ? "#66543f" : "#b5333031"
                faceDark: "#ed201b1b"
            }
            Rectangle {
                anchors.fill: parent
                visible: picker.quiet && (picker.hovered || picker.visualFocus || picker.popup.visible)
                radius: 4
                color: "#57402c"
                border.color: picker.visualFocus ? "#c19058" : "transparent"
            }
        }
        indicator: IconImage {
            x: picker.width - width - (picker.quiet ? 5 : 10)
            anchors.verticalCenter: parent.verticalCenter
            width: picker.quiet ? 12 : 16
            height: width
            source: Qt.resolvedUrl("icons/chevron.svg")
            rotation: picker.popup.visible ? 180 : 0
            color: picker.quiet ? "#ceb08b" : root.gameGold
        }
        delegate: ItemDelegate {
            id: option
            required property int index
            readonly property bool selectedOption: picker.currentIndex === index
            readonly property bool emphasized: selectedOption || highlighted || hovered
            width: options.width - (optionsBar.visible ? optionsBar.width + 2 : 0)
            height: picker.optionHeight
            hoverEnabled: true
            leftPadding: 11
            rightPadding: 11
            highlighted: picker.highlightedIndex === index
            text: picker.textAt(index)
            contentItem: Text {
                text: option.text
                color: option.emphasized ? "#ffe2b3" : "#f4bd87"
                font: picker.font
                style: Text.Outline
                styleColor: "#1e110b"
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
            }
            background: Rectangle {
                radius: 2
                border.color: option.highlighted || option.hovered ? "#dea85b" : option.selectedOption ? "#a86c34" : "#654220"
                gradient: Gradient {
                    GradientStop { position: 0; color: option.emphasized ? "#704018" : "#402719" }
                    GradientStop { position: .12; color: option.emphasized ? "#8b511b" : "#352114" }
                    GradientStop { position: .90; color: option.emphasized ? "#653515" : "#2d1b10" }
                    GradientStop { position: 1; color: option.emphasized ? "#a36528" : "#503219" }
                }
            }
        }
        popup: Popup {
            id: menu
            property real anchorTop: 0
            readonly property real above: Math.max(0, anchorTop - margins)
            readonly property real below: Math.max(0, picker.Window.height - anchorTop - picker.height - margins)
            readonly property real desiredHeight: picker.count * picker.optionHeight + topPadding + bottomPadding
            readonly property bool opensAbove: desiredHeight > below && above > below
            margins: 4
            padding: 3
            width: Math.max(picker.minimumMenuWidth, picker.width)
            height: Math.min(desiredHeight, opensAbove ? above : below)
            y: opensAbove ? -height : picker.height
            contentItem: ListView {
                id: options
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: menu.visible ? picker.delegateModel : null
                currentIndex: picker.highlightedIndex
                ScrollBar.vertical: ScrollBar {
                    id: optionsBar
                    policy: size < 1 ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                    implicitWidth: 8
                    padding: 0
                    background: Rectangle { color: "#492e1a"; radius: 2 }
                    contentItem: Rectangle {
                        color: optionsBar.pressed || optionsBar.hovered ? "#efb173" : "#cd8a51"
                        radius: 2
                    }
                }
            }
            background: GamePlate {
                corner: 4
                faceLight: "#432917"
                faceDark: "#29180f"
            }
            onAboutToShow: anchorTop = picker.mapToItem(null, 0, 0).y
            onOpened: if (picker.currentIndex >= 0) options.positionViewAtIndex(picker.currentIndex, ListView.Contain)
        }
        onActivated: chosen(currentValue)
    }

    component DevicePicker: SettingsPicker {
        required property var devices
        choices: [{ id: "", name: "系统默认" }].concat(devices)
    }

    component RoomLimitPicker: SettingsPicker {
        id: limitPicker
        required property bool live
        quiet: live
        displayText: live ? "成员 " + root.roomCount + " / " + root.roomLimit : currentText
        implicitWidth: Math.ceil(limitText.advanceWidth) + leftPadding + rightPadding + 2
        minimumMenuWidth: live ? Math.ceil(optionText.advanceWidth) + 42 : 0
        Accessible.name: live ? "成员 " + root.roomCount + " 人，调整房间人数上限，当前 " + root.roomLimit + " 人（含房主）"
                              : "房间人数上限（含房主）"
        enabled: !root.opening && !root.roomChange
        choices: [{ id: "1", name: "上限 1 人" }, { id: "2", name: "上限 2 人" },
                  { id: "3", name: "上限 3 人" }, { id: "4", name: "上限 4 人" }]
        defaultChoice: "4"
        selected: String(live ? root.roomLimit : preferences.roomLimit)
        TextMetrics { id: limitText; text: limitPicker.live ? limitPicker.displayText : "上限 4 人"; font: limitPicker.font }
        TextMetrics { id: optionText; text: "上限 4 人"; font: limitPicker.font }
        onChosen: id => root.setRoomLimit(Number(id))
    }

    component SettingsHeading: Label {
        Layout.fillWidth: true
        Layout.topMargin: 9
        font.pixelSize: 17
        font.bold: true
        color: "#ffd2a1"
    }

    component SettingsLabel: Label {
        font.pixelSize: 15
        font.weight: Font.DemiBold
        color: root.settingsAmber
    }

    component SettingsCheck: RowLayout {
        id: setting
        property string text
        property bool checked
        signal toggled(bool next)
        Layout.fillWidth: true
        SettingsLabel {
            Layout.fillWidth: true
            text: setting.text
            wrapMode: Text.Wrap
        }
        SpectateButton {
            Layout.preferredWidth: 57
            checkable: true
            checked: setting.checked
            text: setting.checked ? "开" : "关"
            Accessible.name: setting.text
            onToggled: setting.toggled(checked)
            background: GamePlate {
                corner: 6
                lit: parent.hovered || parent.visualFocus
                enamel: setting.checked
                pressed: parent.down
                faceLight: "#46372d"
                faceDark: "#211c1a"
            }
        }
    }

    ColumnLayout {
        id: updatePanel
        anchors.fill: parent
        anchors.leftMargin: 20
        anchors.rightMargin: 20
        anchors.topMargin: 10
        anchors.bottomMargin: 18
        spacing: 10
        visible: root.settingsOpen && root.settingsPage !== "main"
        onImplicitHeightChanged: if (visible) root.positionRoom()
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: root.settingsInk
            font.pixelSize: 15
            text: root.settingsPage === "update"
                ? root.testVersion + " → " + root.offeredVersion + "\n下载后将在退出游戏时安装。"
                : root.updateMessage
        }
        CheckBox {
            id: stopUpdateReminder
            visible: root.settingsPage === "update"
            implicitHeight: 36
            text: "不再提示此版本"
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight
            visible: root.settingsPage === "update"
            spacing: 10
            SpectateButton {
                Layout.preferredWidth: 120
                Layout.preferredHeight: 42
                font.pixelSize: 15
                highlighted: true
                text: "下载更新"
                onClicked: root.startOfferedUpdate()
            }
            SpectateButton {
                Layout.preferredWidth: 104
                Layout.preferredHeight: 42
                font.pixelSize: 15
                text: "稍后"
                onClicked: root.closeSettingsPage()
            }
        }
    }

    Flickable {
        anchors.fill: parent
        anchors.margins: 15
        visible: root.settingsOpen && root.settingsPage === "main"
        clip: true
        contentWidth: width
        boundsBehavior: Flickable.StopAtBounds
        contentHeight: settingsContent.implicitHeight
        ScrollBar.vertical: ScrollBar {
            id: settingsScrollbar
            policy: ScrollBar.AlwaysOn
            implicitWidth: 10
            padding: 0
            minimumSize: Math.min(1, 24 / Math.max(1, height))
            interactive: size < 1
            Accessible.name: "观战设置滚动条"
            background: Rectangle {
                radius: 2
                color: "#402919"
            }
            contentItem: Rectangle {
                visible: settingsScrollbar.interactive
                radius: 3
                color: settingsScrollbar.pressed || settingsScrollbar.hovered ? "#e3a05a" : "#d18b43"
            }
        }
        ColumnLayout {
            id: settingsContent
            width: Math.max(0, parent.width - settingsScrollbar.width - 10)
            spacing: 6
            SettingsHeading { text: "个人与设备" }
            GridLayout {
                Layout.fillWidth: true
                columns: 2
                columnSpacing: 16
                rowSpacing: root.settingsRowSpacing
                SettingsLabel { text: "你的昵称" }
                TextField {
                    id: settingsName
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.preferredHeight: 40
                    maximumLength: 32
                    leftPadding: 12
                    rightPadding: 12
                    color: root.settingsInk
                    font.weight: Font.DemiBold
                    selectByMouse: true
                    Accessible.name: "你的昵称"
                    onTextEdited: root.queueNickname(text)
                    onEditingFinished: {
                        root.saveNickname(text)
                        text = call.name
                    }
                    background: GamePlate {
                        corner: 6
                        lit: settingsName.activeFocus || settingsName.hovered
                        faceLight: "#b5333031"
                        faceDark: "#ed201b1b"
                    }
                }
                SettingsLabel { text: "麦克风" }
                DevicePicker {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    devices: call.microphoneDevices
                    selected: call.microphoneDevice
                    onChosen: id => call.microphoneDevice = id
                }
                SettingsLabel { text: "耳机／扬声器" }
                DevicePicker {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    devices: call.speakerDevices
                    selected: call.speakerDevice
                    onChosen: id => call.speakerDevice = id
                }
                SettingsLabel { text: "摄像头" }
                DevicePicker {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    devices: call.cameraDevices
                    selected: call.cameraDevice
                    onChosen: id => call.cameraDevice = id
                }
            }
            Label {
                visible: root.devicesListed && !call.microphoneDevices.length &&
                    !call.speakerDevices.length && !call.cameraDevices.length && !call.deviceFailures
                text: "未发现可另选的设备"
            }
            Label {
                visible: !!call.deviceFailures
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: "部分设备检测失败。可使用系统默认，或重新检测。"
            }
            SpectateButton {
                visible: !!call.deviceFailures
                text: "重新检测"
                onClicked: call.listDevices()
            }
            SettingsHeading { text: "观看" }
            RowLayout {
                visible: root.hostControlsVisible && !!root.practiceViewer
                Layout.fillWidth: true
                SettingsLabel { text: "单机联调"; Layout.fillWidth: true }
                SpectateButton {
                    text: "新增虚拟观众"
                    enabled: root.practiceCreated < 3 && root.roomCount < root.roomLimit
                    onClicked: root.openPracticeViewer(root.practiceCreated + 1)
                }
            }
            RowLayout {
                visible: root.hostControlsVisible && root.practiceCreated > 0
                Layout.fillWidth: true
                SettingsLabel { text: "观众身份" }
                SettingsPicker {
                    Layout.fillWidth: true
                    Accessible.name: "虚拟观众身份"
                    choices: Array.from({length: root.practiceCreated}, (_, index) =>
                        ({ id: String(index + 1), name: "虚拟观众 " + (index + 1) }))
                    selected: String(root.selectedPractice)
                    onChosen: slot => root.selectedPractice = Number(slot)
                }
                SpectateButton {
                    text: "切换视角"
                    onClicked: root.openPracticeViewer(root.selectedPractice)
                }
            }
            RowLayout {
                Layout.fillWidth: true
                SettingsLabel { text: "激光笔快捷键" }
                SpectateButton {
                    Layout.fillWidth: true
                    Accessible.name: "激光笔快捷键 " + text
                    text: root.laserCaptureArmed
                        ? (root.laserCaptureError ? "最多两个键，请重试" : "按下 1–2 个键，松开保存")
                        : Array.from(root.laserKeyCodes).map(root.laserKeyName).join(" + ")
                    onClicked: {
                        root.laserCaptureArmed = !root.laserCaptureArmed
                        root.laserCaptureError = false
                        if (root.laserCaptureArmed) forceActiveFocus()
                    }
                }
            }
            SettingsCheck {
                text: "显示他人的标记"
                checked: preferences.showRoomMarks
                onToggled: next => preferences.showRoomMarks = next
            }
            SettingsCheck {
                text: "悬停查看物品说明"
                checked: preferences.inspectCards
                onToggled: next => preferences.inspectCards = next
            }
            RowLayout {
                Layout.fillWidth: true
                SettingsLabel { text: "游戏播放音量" }
                Slider {
                    id: settingsVolume
                    Layout.fillWidth: true
                    from: 0
                    to: 2
                    stepSize: 0.05
                    value: call.shareVolume
                    onMoved: call.shareVolume = value
                    Accessible.name: "游戏播放音量"
                    implicitHeight: 34
                    background: GamePlate {
                        x: settingsVolume.leftPadding
                        y: (settingsVolume.height - height) / 2
                        width: settingsVolume.availableWidth
                        height: 10
                        corner: 4
                        lit: settingsVolume.visualFocus
                        faceLight: "#38261b"
                        faceDark: "#241a14"
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            x: 3
                            width: Math.max(0, (parent.width - 6) * settingsVolume.visualPosition)
                            height: 4
                            radius: 1
                            gradient: Gradient {
                                GradientStop { position: 0; color: "#ffc06d" }
                                GradientStop { position: 1; color: "#b96728" }
                            }
                        }
                    }
                    handle: Rectangle {
                        x: settingsVolume.leftPadding + settingsVolume.visualPosition * (settingsVolume.availableWidth - width)
                        y: (settingsVolume.height - height) / 2
                        width: 21
                        height: 21
                        radius: width / 2
                        gradient: Gradient {
                            GradientStop { position: 0; color: settingsVolume.hovered ? "#ffe9a6" : "#e4b366" }
                            GradientStop { position: 1; color: "#935720" }
                        }
                        border.color: settingsVolume.visualFocus ? "#fff1b9" : "#67391d"
                        Rectangle {
                            anchors.fill: parent
                            anchors.margins: 3
                            radius: width / 2
                            gradient: Gradient {
                                GradientStop { position: 0; color: settingsVolume.pressed ? "#93daef" : "#559fcb" }
                                GradientStop { position: 1; color: "#234b66" }
                            }
                        }
                    }
                }
                Label { text: Math.round(call.shareVolume * 100) + "%"; color: root.settingsInk }
            }
            SettingsCheck {
                text: "观看时显示播放帧率"
                checked: preferences.showFps
                onToggled: next => preferences.showFps = next
            }
            SettingsCheck {
                text: "镜像本地摄像头画面"
                checked: preferences.mirrorSelf
                onToggled: next => preferences.mirrorSelf = next
            }
            SettingsHeading { text: "录制" }
            GridLayout {
                Layout.fillWidth: true
                columns: 2
                columnSpacing: 16
                rowSpacing: root.settingsRowSpacing
                SettingsLabel { text: "房主录制分辨率" }
                SettingsPicker {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Accessible.name: "房主录制分辨率"
                    enabled: !call.recording.length
                    choices: [{id: "720", name: "720p"}, {id: "1080", name: "1080p"}, {id: "1440", name: "1440p"}]
                    defaultChoice: "1080"
                    selected: preferences.recordingResolution
                    onChosen: id => preferences.recordingResolution = id
                }
                SettingsLabel { text: "录像格式" }
                SettingsPicker {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Accessible.name: "录像格式"
                    enabled: !call.recording.length
                    choices: [{id: "mkv", name: "MKV"}, {id: "mp4", name: "MP4"}]
                    defaultChoice: "mp4"
                    selected: preferences.recordingFileType
                    onChosen: id => preferences.recordingFileType = id
                }
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: "观众的录像以收到的画面为准。"
            }
            RowLayout {
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    elide: Text.ElideMiddle
                    text: preferences.recordingFolder.toString() || "Windows 视频"
                }
                SpectateButton { text: "更改目录"; onClicked: recordingFolder.open() }
                SpectateButton { visible: !!call.recorded; text: "打开录像目录"; onClicked: call.showRecorded() }
            }
            SettingsCheck {
                text: "录制房间语音"
                checked: preferences.recordRoomVoice
                onToggled: next => preferences.recordRoomVoice = next
            }
            SettingsCheck {
                text: "录制游戏声音"
                checked: preferences.recordGameSound
                onToggled: next => preferences.recordGameSound = next
            }
            SettingsCheck {
                text: "观众离开提示音"
                checked: preferences.leaveSound
                onToggled: next => preferences.leaveSound = next
            }
            SettingsHeading { text: "更新" }
            RowLayout {
                Layout.fillWidth: true
                Label { Layout.fillWidth: true; text: root.testVersion }
                SpectateButton {
                    text: "检查测试版更新"
                    enabled: !root.updateChecking && !root.updateCheckAt
                    onClicked: root.checkUpdate(true)
                }
            }
            Label {
                visible: text.length > 0
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: root.updateMessage
            }
            Label {
                visible: root.hosting
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: "Alt+Shift+S 聚焦共享条，Alt+Shift+D 聚焦通话面板。将指针放在本机面板上按 Alt+Shift+P 可复制面板截图。"
            }
        }
    }
}
