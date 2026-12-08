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
import "SpectateCardSnapshot.js" as CardSnapshot

ApplicationWindow {
    id: root
    required property string gameWindow
    required property string roomApi
    required property string testVersion
    property string embeddedKey: ""
    property string practiceRoom: ""
    property int practiceSlot: 0
    property var practiceViewer: null
    property var cardArt: ({})
    readonly property bool practiceMode: practiceRoom.length > 0
    property bool practiceStarted: false
    property bool practiceShown: true
    property bool practiceExiting: false
    property int practiceCreated: 0
    property int selectedPractice: 1
    property bool overlayAvailable: false
    property bool viewerAvailable: false
    property bool speakerAvailable: false
    property bool chatAvailable: false
    property bool quickChatAvailable: false
    property bool toastAvailable: false
    property bool toolbarHintAvailable: false
    property bool annotationAvailable: false
    property int companionPid: 0
    property bool laserActive: false
    property bool laserHold: false
    property string shortcutCapture: ""
    readonly property bool laserCaptureArmed: shortcutCapture.length > 0
    property string shortcutCaptureError: ""
    property string laserCaptureResult: ""
    readonly property list<int> laserKeyCodes: preferences.laserShortcut.length
        ? preferences.laserShortcut.split("+").map(Number)
        : /^F[6-9]$/.test(preferences.laserKey) ? [111 + Number(preferences.laserKey.slice(1))] : [18]
    property point gamePointer: Qt.point(-1, -1)
    readonly property list<int> enchantKeyCodes: preferences.enchantShortcut.split("+").map(Number)
    property bool inspectEnchants: false
    property rect captureClient: Qt.rect(0, 0, 1, 1)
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
    property var roomNicknames: ({})
    property bool roomSupportsRenaming: false
    property string nicknamePeer: ""
    property bool editingOwnNickname: false
    property bool nicknamePending: false
    property string nicknameError: ""
    property string personalNicknameStatus: ""
    property string checkedNickname: ""
    property bool checkingFromRoster: false
    property bool ownsRoomLease: false
    property int roomLimit: 4
    property int roomCount: 0
    property real roomLeaseAt: 0
    readonly property int settingsRowSpacing: 10
    readonly property real maxGameVolume: 1
    readonly property var shareResolutions: [
        { id: "1440", name: "1440p（2K）" }, { id: "1080", name: "1080p" }, { id: "720", name: "720p" }
    ]
    readonly property var recordResolutions: [
        { id: "720", name: "720p" }, { id: "1080", name: "1080p" }, { id: "1440", name: "1440p" }
    ]
    readonly property var recordFormats: [{ id: "mkv", name: "MKV" }, { id: "mp4", name: "MP4" }]
    property string settingsPage: "main"
    property bool returnToSettings: false
    property string offeredVersion: ""
    property string updateMessage: ""
    property real updateCheckAt: 0
    property bool updateChecking: false
    property bool uninstallPending: false
    readonly property bool canUninstall: !practiceMode && !uninstallPending &&
        !updateChecking && !updateCheckAt && !stagedVersion.length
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
    readonly property bool opening: roomSession.opening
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
    property bool copied: false
    property bool settingsOpen: false
    property Item hoveredCommand: null
    readonly property real toolbarHintCenter: hoveredCommand
        ? hoveredCommand.mapToItem(null, hoveredCommand.width / 2, 0).x : 0
    readonly property real toolbarHintBottom: hoveredCommand
        ? hoveredCommand.mapToItem(null, 0, hoveredCommand.height).y : 0
    property int panelWidth: 520
    property int panelHeight: 230
    readonly property int compactWidth: practiceMode ? 244 : 164
    readonly property int expandedWidth: Math.min(gameWidth, Math.ceil(hostCommands.implicitWidth) + 12)
    property var speakerNames: []
    property string watchedPeer: ""
    readonly property bool joined: call.state === CallController.InRoom
    readonly property bool watching: joined && !hosting
    readonly property bool videoFrameAvailable: picture.pictureSize.width > 0
    readonly property bool viewerVisible: watching && viewerAvailable && gameFocused &&
        (!practiceMode || practiceShown)
    readonly property bool laserAvailable: roomMarks.ready && gameFocused && !settingsOpen &&
        (!hosting || annotationAvailable) &&
        (hosting ? call.sharing : viewerVisible && viewFrame() > 0)
    readonly property string roomNotice: (!toastAvailable && copied ? "房间号已复制" : "")
        || arrivalNotice || status || call.notice
    readonly property bool hostControlsVisible: gameFocused && hosting && joined && call.sharing
    readonly property bool roomControlsVisible: hostControlsVisible || viewerVisible
    readonly property bool toolbarEngaged: toolbarPointerInside || (toolbarKeyboard && active)
    readonly property bool toolbarShouldCollapse: roomControlsVisible && !collapsed && !settingsOpen &&
        !membersVisible && !toolbarEngaged
    property int fps: 0
    property real lastFrames: 0
    property real lastSample: 0
    property real lastFrame: 0
    property bool hasPicture: false
    property bool stalled: false
    property int fpsSamples: 0

    width: panelWidth
    height: panelHeight
    minimumWidth: settingsOpen && settingsPage !== "main" ? Math.min(360, gameWidth)
        : hosting || watching ? Math.min(compactWidth, gameWidth) : Math.min(420, gameWidth)
    minimumHeight: hosting || watching ? 40 : 44
    flags: Qt.Window | Qt.FramelessWindowHint
    visible: overlayAvailable && gameFocused &&
        (practiceMode ? practiceShown : !embedded || roomControlsVisible || settingsOpen)
    title: "Bazaar Spectate · 观战"
    color: "transparent"
    Material.theme: Material.Dark
    Material.accent: "#d5a355"
    Material.background: gameInk
    Material.foreground: "#f1dcc1"
    font.family: "Microsoft YaHei UI"

    readonly property alias callController: call
    readonly property alias spectatePreferences: preferences
    property var nativeWindowFocus: null

    function focusSurface(surface) {
        if (nativeWindowFocus) nativeWindowFocus.activate(surface)
        else surface.requestActivate()
    }

    Settings {
        id: preferences
        category: "spectate"
        property alias name: call.name
        property url recordingFolder
        property bool showFps: true
        property bool textClarity: true
        property bool leaveSound: false
        property bool mirrorSelf: true
        property real roomVoiceVolume: 1.0
        property bool roomVoiceDefaultMigrated: false
        property bool recordGameSound: true
        property bool recordRoomVoice: true
        property string skippedTestVersion
        property string recordingResolution: "1080"
        property string sharingResolution: "1440"
        property string recordingFileType: "mp4"
        property point speakerPosition: Qt.point(1, .2)
        property point quickChatPosition: Qt.point(0, 1)
        property string roomClientKey
        property int roomLimit: 4
        property string laserKey: "Alt"
        property string laserShortcut: ""
        property string enchantShortcut: "17"
        property bool practiceNamed: false
        property bool showRoomMarks: true
        property bool inspectCards: true

        Component.onCompleted: {
            if (roomVoiceDefaultMigrated) return
            if (roomVoiceVolume === 1.25) roomVoiceVolume = 1.0
            roomVoiceDefaultMigrated = true
        }
    }

    Binding { target: call; property: "roomVoiceVolume"; value: preferences.roomVoiceVolume }

    function viewFrame() {
        if (hosting) return call.annotationClock()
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
            shortcutCapture = ""
            shortcutCaptureError = ""
        }
        laserHold = false
        laserActive = false
    }

    function finishLaserCapture(keys) {
        if (!laserCaptureArmed || !keys.length) return
        if (keys.length > 2) {
            shortcutCaptureError = "最多两个键，请重试"
            return
        }
        const binding = keys.map(Number).sort((a, b) => a - b).join("+")
        const other = Array.from(shortcutCapture === "laser" ? enchantKeyCodes : laserKeyCodes)
            .sort((a, b) => a - b).join("+")
        if (binding === other) {
            shortcutCaptureError = "快捷键已被占用，请重试"
            return
        }
        if (shortcutCapture === "laser") preferences.laserShortcut = binding
        else preferences.enchantShortcut = binding
        shortcutCapture = ""
        shortcutCaptureError = ""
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
        running: root.practiceMode && root.overlayAvailable && !root.practiceStarted
        onTriggered: {
            root.practiceStarted = true
            if (!preferences.practiceNamed) {
                root.saveNickname("虚拟观众 " + root.practiceSlot)
                preferences.practiceNamed = true
            }
            root.raise()
            root.focusSurface(root)
            root.requestRoom(false, root.practiceRoom)
        }
    }

    onLaserAvailableChanged: if (!laserAvailable && laserActive) cancelLaser()
    onLaserActiveChanged: {
        console.info("Spectate laser", laserActive ? (laserHold ? "hold" : "toggle") : "off",
                     hosting ? "host" : "viewer", "camera", call.camera)
        if (!hosting) return
        ++placementRevision
        if (laserActive) Qt.callLater(function() {
            if (root.laserActive && annotationSurface.visible) root.focusSurface(annotationSurface)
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
        visible: root.hostControlsVisible && root.annotationAvailable && !root.settingsOpen &&
            (root.laserActive || hostMarks.hasLocalTrail || roomMarks.visibleMarks.length > 0)
        SpectateMarkLayer {
            id: hostMarks
            anchors.fill: parent
            marks: roomMarks
            frameNow: root.viewFrame
            drawing: root.laserActive
            cursor: Qt.point(root.gamePointer.x * width, root.gamePointer.y * height)
            videoRect: Qt.rect(0, 0, width, height)
        }
    }

    function requestRoom(asHost, requestedCode) {
        if (opening || roomSession.closing || hostReady || call.state !== CallController.Idle)
            return
        if (!asHost && (!overlayAvailable || !viewerAvailable)) {
            status = "无法打开游戏内观战界面"
            return
        }
        if (!overlayAvailable) {
            status = asHost ? "无法打开游戏内共享控件。" : "无法打开游戏内播放器。"
            return
        }
        const number = (requestedCode || invite.text).trim().toUpperCase()
        if (!asHost && !validRoomCode(number)) {
            status = "请输入八位房间号"
            return
        }
        if (!preferences.roomClientKey)
            preferences.roomClientKey = call.newSpectateClientKey()
        discardOpening = false
        status = "正在连接房间…"
        roomSession.open(roomApi + "/rooms", asHost, number,
                { clientKey: preferences.roomClientKey, limit: preferences.roomLimit })
    }

    function finishOpeningRoom(asHost, code, request, timedOut, reply) {
        const discard = discardOpening
        discardOpening = false
        if (!reply) {
            status = discard ? "" : timedOut ? "连接房间超时，请重试"
                : request.status === (asHost ? 201 : 200) ? "房间服务返回了无效数据" : roomError(request)
            return
        }
        roomCode = code
        roomToken = reply.token
        ownsRoomLease = asHost
        updateRoomMembers(reply)
        if (discard) {
            closeRoom()
            return
        }
        hosting = asHost
        status = ""
        const link = typeof reply.dualStackLink === "string" && reply.dualStackLink.length
                ? reply.dualStackLink : reply.link
        if (asHost && embedded) {
            hostReady = true
            status = "正在启动游戏共享…"
            pendingHostLink = link
            return
        }
        enterRoom(link, asHost)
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
        roomSupportsRenaming = !!reply.nicknames && typeof reply.nicknames === "object"
        const nicknames = {}
        if (roomSupportsRenaming) {
            for (const peer of reply.peers) {
                const nickname = reply.nicknames[peer]
                if (typeof nickname === "string" && nickname.length && nickname.length <= 32)
                    nicknames[peer] = nickname
            }
        }
        roomNicknames = nicknames
        call.setSpectatePeers(reply.peers)
        if (root.joined) refreshMembers()
    }

    SpectateRoomSession {
        id: roomSession
        endpoint: root.roomApi + "/rooms/" + root.roomCode
        token: root.roomToken
        ownsLease: root.ownsRoomLease
        peer: () => call.spectatePeerId()
        createJoinAttempt: () => call.newSpectateClientKey()
        onOpenCompleted: (asHost, code, request, timedOut, reply) =>
            root.finishOpeningRoom(asHost, code, request, timedOut, reply)
        onLeaveCompleted: if (root.quitting) root.finishClose()
        onSnapshotReceived: reply => root.updateRoomMembers(reply)
        onMembershipLost: request => {
            call.leave()
            root.status = root.roomError(request)
        }
        onChangeCompleted: (request, timedOut, valid) => {
            if (root.nicknamePending) {
                root.nicknamePending = false
                if (valid) {
                    if (root.editingOwnNickname) call.name = nicknameEditor.draft.trim()
                    root.closeSettingsPage()
                } else if (timedOut) root.nicknameError = "改名超时，请重试"
                else if (request.status === 404) root.nicknameError = "该成员已离开，或房间服务未更新"
                else if (request.status === 403) root.nicknameError = "当前没有修改该成员昵称的权限"
                else root.nicknameError = root.nicknameResponseError(request)
                return
            }
            if (valid) root.status = ""
            else if (timedOut) root.status = "房间操作超时，请重试"
            else root.status = request.status === 200 ? "房间服务返回了无效数据" : root.roomError(request)
        }
    }

    function setRoomLimit(next) {
        preferences.roomLimit = next
        if (ownsRoomLease) roomSession.change("POST", "", { limit: next })
    }

    function enterRoom(link, asHost) {
        status = ""
        call.muted = true
        call.camera = false
        call.openSpectateRoom(link, asHost, true)
        roomSession.poll()
        if (call.state === CallController.Idle) {
            closeRoom()
            hosting = false
            status = call.notice || "加入房间失败"
        } else if (asHost) {
            call.shareGameWindow(gameWindow, Number(preferences.sharingResolution))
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
                root.focusSurface(root)
            }
            break
        case "practiceReturn": if (practiceMode) returnFromPractice(); break
        case "practiceStop":
            if (practiceMode) {
                practiceExiting = true
                close()
            }
            break
        case "visibleCards":
            if (hosting && call.sharing && roomMarks.ready) {
                const snapshot = CardSnapshot.fromCommand(request)
                if (!snapshot) break
                if (captureClient !== Qt.rect(0, 0, 1, 1))
                    for (const card of snapshot.cards) {
                        const [x, y, width, height] = card.rect
                        card.rect = [captureClient.x + x * captureClient.width, captureClient.y + y * captureClient.height,
                            width * captureClient.width, height * captureClient.height]
                    }
                roomMarks.sendCards(snapshot)
            }
            break
        case "host":
            if (nicknameSave.running) saveNickname()
            requestRoom(true)
            break
        case "focusToolbar": focusToolbar(); break
        case "focusSpeaker": focusSpeaker(); break
        case "members": toggleMembers(); break
        case "copyPanel":
            if (root.hostControlsVisible || root.watching || root.settingsOpen) ++root.panelCaptureRevision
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
        case "chat":
            chatSent = request.value.trim().length > 0 && request.value.length <= 500 && call.say(request.value)
            ++chatReply
            break
        case "micDevice": call.microphoneDevice = request.value; break
        case "speakerDevice": call.speakerDevice = request.value; break
        case "cameraDevice": call.cameraDevice = request.value; break
        case "devices":
            call.listDevices()
            devicesListed = true
            break
        case "mirror": preferences.mirrorSelf = !preferences.mirrorSelf; break
        case "fps": preferences.showFps = !preferences.showFps; break
        case "textClarity": preferences.textClarity = request.value === "true"; break
        case "gameVolume": call.shareVolume = Number(request.value); break
        case "roomVoiceVolume": {
            const volume = Number(request.value)
            if (Number.isFinite(volume)) preferences.roomVoiceVolume = Math.max(0, Math.min(call.maxVolume, volume))
            break
        }
        case "folder": chooseRecordingDirectory(); break
        case "update": checkUpdate(true); break
        case "uninstall": startUninstall(); break
        case "applyUpdate":
            if (embedded && !overlayAvailable && offeredVersion && offeredVersion !== stagedVersion &&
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
        case "sharingResolution":
            if (shareResolutions.some(choice => choice.id === request.value))
                preferences.sharingResolution = request.value
            break
        case "recordVoice": preferences.recordRoomVoice = !preferences.recordRoomVoice; break
        case "recordSound": preferences.recordGameSound = !preferences.recordGameSound; break
        case "recordingResolution":
            if (!call.recording.length && recordResolutions.some(choice => choice.id === request.value))
                preferences.recordingResolution = request.value
            break
        case "recordingFileType":
            if (!call.recording.length && recordFormats.some(choice => choice.id === request.value))
                preferences.recordingFileType = request.value
            break
        case "close":
            if (nicknameSave.running) saveNickname()
            gameShutdown = true
            if (!opening && !hostReady && !roomSession.closing && call.state === CallController.Idle) Qt.quit()
            else root.close()
            break
        }
    }

    function recordGame() {
        call.recordGameConfigured(preferences.recordingFolder, preferences.recordGameSound,
                                  Number(preferences.recordingResolution), preferences.recordingFileType,
                                  preferences.recordRoomVoice)
    }

    function chooseRecordingDirectory() {
        if (recordingFolder.visible) return
        recordingFolder.currentFolder = preferences.recordingFolder.toString()
            ? preferences.recordingFolder : StandardPaths.writableLocation(StandardPaths.MoviesLocation)
        recordingFolder.open()
    }

    function openAuxiliarySettings(page) {
        returnToSettings = settingsOpen && settingsPage === "main"
        settingsPage = page
        settingsOpen = true
        positionRoom()
        Qt.callLater(function() { if (root.settingsOpen) root.focusSurface(root) })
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
        if (uninstallPending) return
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
        if (uninstallPending) return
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

    function startUninstall() {
        if (!canUninstall) return
        uninstallPending = true
        updateCheckAt = Date.now() - 1
        if (settingsPage === "uninstall") {
            settingsPage = "uninstall-progress"
            positionRoom()
        }
        if (call.launchSpectateUninstaller()) {
            updateMessage = "正在准备卸载…"
        } else {
            uninstallPending = false
            updateCheckAt = 0
            updateMessage = "无法启动卸载程序，请稍后重试。"
        }
    }

    property bool manualUpdateCheck: false
    Timer {
        interval: 1000
        running: root.gameFocused && !root.practiceMode && !root.autoChecked
        onTriggered: {
            root.autoChecked = true
            if (!root.embedded || root.overlayAvailable) root.checkUpdate(false)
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
                if (!root.embedded || root.overlayAvailable) {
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
            if (!status.length) {
                if (root.uninstallPending && Date.now() - root.updateCheckAt > 10000) {
                    root.updateMessage = "卸载程序未返回状态，请检查安装目录。"
                    root.uninstallPending = false
                    root.updateCheckAt = 0
                }
                return
            }
            root.updateMessage = status
            if (status.startsWith("正在")) return
            if (root.uninstallPending) root.uninstallPending = status.startsWith("已确认卸载")
            const staged = /^(\d+\.\d+\.\d+-dev\.\d+) 已下载/.exec(status)
            if (staged) root.stagedVersion = staged[1]
            root.updateCheckAt = 0
        }
    }

    Timer {
        running: root.embedded || root.practiceMode
        interval: 100
        repeat: true
        onTriggered: {
            for (const request of gameChannel.commands()) root.command(request)
            gameChannel.publish(JSON.stringify({
                status: root.status || call.notice, hosting: root.hosting && call.sharing,
                hostReady: root.hostReady,
                settingsOpen: root.settingsOpen, settingsProtected: root.overlayAvailable,
                joining: root.opening || root.hostReady || call.state === CallController.Joining, joined: root.joined,
                watching: root.watching,
                name: call.name, roomCode: root.hosting ? "" : root.roomCode,
                muted: call.muted, microphoneLevel: call.microphoneLevel, camera: call.camera, volume: call.shareVolume,
                roomVoiceVolume: call.roomVoiceVolume,
                roomCount: root.roomCount, roomLimit: root.roomToken ? root.roomLimit : preferences.roomLimit,
                laserAvailable: root.laserAvailable, laserActive: root.laserActive,
                laserKeys: Array.from(root.laserKeyCodes),
                laserKey: Array.from(root.laserKeyCodes).map(root.laserKeyName).join(" + "),
                practiceShown: root.practiceMode && root.practiceShown, practiceSlot: root.practiceSlot,
                inspectionCards: roomMarks.cardSnapshots.length
                    ? roomMarks.cardSnapshots[roomMarks.cardSnapshots.length - 1].items.length : 0,
                inspectionVisible: root.watching && !!pictureMarks.inspectedCard,
                inspectionEnchantRows: pictureMarks.inspectedCard?.enchantments?.length || 0,
                inspectEnchants: root.inspectEnchants,
                annotationShown: roomMarks.shown,
                viewerVisible: root.viewerVisible,
                viewerWidth: viewerSurface.visible ? viewerSurface.width : 0,
                viewerHeight: viewerSurface.visible ? viewerSurface.height : 0,
                membersVisible: membersPanel.visible,
                textClarity: preferences.textClarity,
                cameraPreviewReady: speakerDock.localFrameAvailable,
                remoteCameraReady: speakerDock.remoteFrameAvailable,
                laserTrailVisible: root.hosting ? hostMarks.hasLocalTrail : pictureMarks.hasLocalTrail,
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
                updateAvailable: !root.overlayAvailable && !!root.offeredVersion && !root.updateChecking &&
                                 !root.updateCheckAt && root.offeredVersion !== root.stagedVersion,
                copied: root.copied,
                recordFileType: preferences.recordingFileType, recordResolution: preferences.recordingResolution,
                recordResolutions: root.recordResolutions, recordFormats: root.recordFormats,
                sharingResolution: preferences.sharingResolution, shareResolutions: root.shareResolutions,
                maxGameVolume: root.maxGameVolume, version: root.testVersion
            }))
        }
    }

    function closeRoom() {
        roomSession.leave()
        roomToken = ""
        roomNicknames = ({})
        roomSupportsRenaming = false
        nicknamePending = false
        if (settingsPage === "nickname") closeSettingsPage()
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
            } else roomSession.poll()
        }
    }

    function positionRoom() {
        if (settingsOpen) {
            panelWidth = Math.min(settingsPage === "main" ? 590 : 408, gameWidth)
            const desiredHeight = settingsPage === "main" ? 630 : Math.ceil(updatePanel.implicitHeight) + 76
            panelHeight = Math.min(desiredHeight, Math.floor(placementArea.height))
        } else if (hosting || watching) {
            panelWidth = collapsed ? Math.min(gameWidth, compactWidth) : expandedWidth
            panelHeight = collapsed ? 40 : Math.min(placementArea.height,
                52 + controlsFlow.implicitHeight + (membersVisible ? membersPanel.implicitHeight + 12 : 0))
        } else {
            panelWidth = 520
            panelHeight = 230
        }
    }

    onChatVisibleChanged: {
        ++placementRevision
        if (chatVisible)
            Qt.callLater(function() { if (root.chatVisible) root.focusSurface(chatWindow) })
    }
    onMembersVisibleChanged: positionRoom()
    onSettingsOpenChanged: {
        if (!settingsOpen) shortcutCapture = ""
        if (!settingsOpen && recordingFolder.visible) recordingFolder.close()
        if (!settingsOpen && nicknameSave.running) saveNickname()
        positionRoom()
    }
    onToolbarShouldCollapseChanged: updateToolbar()
    onQuickPointerInsideChanged: quickChat.scheduleCollapse()
    onGameWidthChanged: if (hosting || watching || settingsOpen) positionRoom()
    onPlacementAreaChanged: if (watching || settingsOpen) positionRoom()
    onExpandedWidthChanged: if ((hosting || watching) && !collapsed && !settingsOpen) positionRoom()
    onCollapsedChanged: if (hosting || watching) {
        if (collapsed) hoveredCommand = null
        positionRoom()
        console.info("Spectate sharing toolbar collapsed", collapsed)
    }
    onToolbarPointerInsideChanged: {
        if (toolbarPointerInside && collapsed && roomControlsVisible && !settingsOpen)
            collapsed = false
    }
    onActiveChanged: if (hosting || watching) {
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

    function toggleMembers() {
        if (!roomControlsVisible || settingsOpen) return
        collapsed = false
        membersVisible = !membersVisible
    }

    function openSharedSettings() {
        if (embedded && !overlayAvailable) return
        settingsPage = "main"
        call.listDevices()
        devicesListed = true
        settingsPane.resetNickname()
        settingsOpen = true
        Qt.callLater(function() { if (root.settingsOpen) root.focusSurface(root) })
    }

    function roomDisplayName(peerId, personalName) {
        return roomNicknames[peerId] || personalName
    }

    function openNicknameEditor(peerId, name, own) {
        if (nicknamePending) return
        nicknamePeer = peerId
        editingOwnNickname = own
        nicknameError = ""
        nicknameEditor.draft = name
        openAuxiliarySettings("nickname")
        Qt.callLater(function() {
            if (root.settingsPage !== "nickname" || !root.settingsOpen) return
            nicknameEditor.focusDraft()
        })
    }

    function commitMemberNickname(nickname) {
        if (nicknamePending) return
        if (editingOwnNickname && !roomNicknames[nicknamePeer]) {
            saveNickname(nickname, true)
            return
        }
        if (roomSession.changing) {
            nicknameError = "房间操作正在进行，请稍后重试"
            return
        }
        nicknameError = ""
        nicknamePending = true
        if (!roomSession.rename(nicknamePeer, nickname)) {
            nicknamePending = false
            nicknameError = "房间连接已关闭"
        }
    }

    function nicknameResponseError(request) {
        let code = ""
        try { code = JSON.parse(request.responseText).error } catch (_) {}
        if (code === "reserved_nickname") return "这个昵称不可用，请换一个"
        if (code === "invalid_nickname") return "昵称格式无效，请换一个"
        return "昵称校验暂不可用，请重试"
    }

    function queueNickname(value) {
        if (!checkingFromRoster) personalNicknameCheck.cancel()
        personalNicknameStatus = ""
        nicknameSave.draft = value
        nicknameSave.restart()
    }

    function saveNickname(value = nicknameSave.draft, fromRoster = false) {
        nicknameSave.stop()
        const name = value.trim()
        if (!name.length) return
        if (personalNicknameCheck.active && checkingFromRoster && !fromRoster) return
        if (name === call.name) {
            if (fromRoster) closeSettingsPage()
            return
        }
        if (personalNicknameCheck.active && name === checkedNickname && fromRoster === checkingFromRoster) return
        checkedNickname = name
        checkingFromRoster = fromRoster
        if (fromRoster) {
            nicknamePending = true
            nicknameError = ""
        } else {
            personalNicknameStatus = "正在保存昵称…"
        }
        personalNicknameCheck.send("POST", roomApi + "/nicknames/check", "", { name })
    }

    SpectateRoomRequest {
        id: personalNicknameCheck
        onCompleted: (request, timedOut) => {
            const fromRoster = root.checkingFromRoster
            root.checkingFromRoster = false
            if (fromRoster && !root.nicknamePending) return
            if (!timedOut && request.status === 200) {
                call.name = root.checkedNickname
                if (fromRoster) {
                    root.nicknamePending = false
                    root.closeSettingsPage()
                } else {
                    root.personalNicknameStatus = ""
                }
            } else {
                const message = timedOut ? "昵称校验超时，请重试" : root.nicknameResponseError(request)
                if (fromRoster) {
                    root.nicknamePending = false
                    root.nicknameError = message
                } else {
                    root.personalNicknameStatus = message
                }
            }
        }
    }

    function focusToolbar() {
        if (!roomControlsVisible) return
        toolbarKeyboard = true
        collapsed = false
        root.focusSurface(root)
        Qt.callLater(function() { shareEnd.forceActiveFocus(Qt.ShortcutFocusReason) })
    }

    function focusSpeaker() {
        if (!speakerDock.visible) return
        if (speakerDock.mode === "tab") speakerDock.mode = "summary"
        speakerDock.keyboardInUse = true
        root.focusSurface(speakerDock)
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
                active.push(roomDisplayName(person.peerId, person.name || person.peer))
            if (person.camera && person.cameraShown)
                available.push(person)
        }
        speakerNames = active
        const selected = available.find(person => person.peerId === speakerDock.selectedPeer)
        if (speakerDock.selectedPeer && !selected) speakerDock.selectedPeer = ""
        const previous = available.find(person => person.peerId === speakerDock.cameraPeer)
        const next = selected || (previous && previous.speaking ? previous
            : available.find(person => person.speaking) || previous || available[0])
        const candidate = next ? next.peerId : ""
        if (!previous) {
            cameraSwitch.stop()
            speakerDock.cameraPeer = candidate
            speakerDock.cameraName = next ? roomDisplayName(candidate, next.name || next.peer) : ""
        } else if (candidate !== speakerDock.cameraPeer) {
            if (!cameraSwitch.running || cameraSwitch.peer !== candidate) {
                cameraSwitch.peer = candidate
                cameraSwitch.name = roomDisplayName(candidate, next.name || next.peer)
                cameraSwitch.restart()
            }
        } else {
            cameraSwitch.stop()
            speakerDock.cameraName = roomDisplayName(previous.peerId, previous.name || previous.peer)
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
        target: call.chat
        property: "reading"
        value: chatWindow.visible && (root.hosting || chatWindow.active)
    }

    function openLink(link) {
        showNormal()
        raise()
        root.focusSurface(root)
        return true
    }

    function finishClose() {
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
        if (mayClose || (!quitting && !opening && !hostReady && !roomSession.closing &&
                        call.state === CallController.Idle)) {
            if (practiceMode) Qt.callLater(Qt.quit)
            return
        }
        event.accepted = false
        if (quitting)
            return
        quitting = true
        roomSession.abandonOpening()
        if (hostReady) {
            hostReady = false
            pendingHostLink = ""
            closeRoom()
        }
        if (call.state !== CallController.Idle)
            call.leave()
        if (!roomSession.closing) finishClose()
    }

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
        onTriggered: if (root.toolbarShouldCollapse) root.collapsed = true
    }
    Timer {
        id: cameraSwitch
        interval: 750
        property string peer
        property string name
        onTriggered: {
            speakerDock.cameraPeer = peer
            speakerDock.cameraName = name
            if (root.joined) root.refreshMembers()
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
        running: root.watching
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
            if (!root.viewerVisible) root.lastFrame = now
            root.stalled = root.viewerVisible && root.hasPicture && now - root.lastFrame > 2000
            root.standalonePictureReady = root.hasPicture && !root.stalled && root.videoFrameAvailable
            root.lastFrames = frames
            root.lastSample = now
            if (++root.fpsSamples % 5 === 0)
                console.info("Spectate game-video submission FPS", root.fps,
                             picture.pictureSize.width, picture.pictureSize.height,
                             root.viewerVisible ? "visible" : "hidden")
            if (root.hasPicture && !root.videoFrameAvailable && root.joined)
                root.status = "等待房主画面…"
            else if (root.videoFrameAvailable)
                root.status = ""
        }
    }

    CallController {
        id: call
        gameCompanion: true
        muted: true
        video: picture
        preview: camera && root.joined && root.speakerAvailable ? dockSelf : null
        onCameraChanged: {
            if (camera && root.roomControlsVisible && root.speakerAvailable) {
                speakerDock.selfPinned = true
                speakerDock.mode = "camera"
                selfPreviewTimer.restart()
            } else if (!camera) {
                speakerDock.selfPinned = false
                selfPreviewTimer.stop()
                dockSelf.clear()
            }
        }
        onStateChanged: {
            if (state === CallController.InRoom && !root.hosting) {
                root.status = "等待房主画面…"
                root.collapsed = true
                root.positionRoom()
                Qt.callLater(function() { if (root.watching && root.visible) root.focusSurface(root) })
            }
            if (state !== CallController.Idle)
                return
            root.closeRoom()
            root.hosting = false
            root.collapsed = false
            root.chatVisible = false
            root.membersVisible = false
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
        enabled: !root.opening && !root.laserActive
        onActivated: {
            if (root.settingsOpen)
                root.closeSettingsPage()
            else if (root.chatVisible)
                root.chatVisible = false
            else if (root.membersVisible)
                root.membersVisible = false
            else if (root.roomControlsVisible && !root.collapsed)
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
        enabled: root.roomControlsVisible
        onActivated: root.focusToolbar()
    }
    Shortcut {
        sequence: "Alt+Shift+D"
        context: Qt.ApplicationShortcut
        enabled: root.roomControlsVisible
        onActivated: root.focusSpeaker()
    }
    Shortcut {
        sequence: "Alt+Shift+P"
        context: Qt.ApplicationShortcut
        enabled: root.hostControlsVisible || root.watching || root.settingsOpen
        onActivated: ++root.panelCaptureRevision
    }

    component GamePlate: SpectatePlate { motionEnabled: root.motionEnabled }

    component SpectateButton: SpectateActionButton { motionEnabled: root.motionEnabled }

    component RosterIdentity: RowLayout {
        id: identity
        required property string nickname
        required property string detail
        property bool speaking: false
        spacing: 9

        Rectangle {
            Layout.preferredWidth: 30
            Layout.preferredHeight: 30
            radius: 7
            color: identity.speaking ? "#5c4229" : "#422f23"
            border.color: identity.speaking ? root.gameGold : "#806148"
            Label {
                anchors.centerIn: parent
                text: identity.nickname.trim().slice(0, 1).toUpperCase()
                color: root.settingsInk
                font.bold: true
                Accessible.ignored: true
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            spacing: 1
            Label {
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: identity.nickname
                textFormat: Text.PlainText
                color: root.settingsInk
                font.bold: true
                ToolTip.visible: truncated && nameHover.hovered
                ToolTip.text: text
                ToolTip.delay: 500
                HoverHandler { id: nameHover }
            }
            Label {
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: identity.detail
                color: identity.speaking ? root.gameGold : "#d4b696"
                font.pixelSize: 12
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
            onCameraChanged: Qt.callLater(root.refreshMembers)
            onCameraShownChanged: Qt.callLater(root.refreshMembers)
        }
    }

    header: ToolBar {
        implicitHeight: (root.hosting || root.watching) && !root.settingsOpen ? 40 : 44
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
                font.pixelSize: root.settingsOpen ? 27 : root.hosting || root.watching ? 13 : 17
                font.bold: true
                text: root.settingsOpen ? (root.settingsPage === "main" ? "观战设置"
                    : root.settingsPage.startsWith("uninstall") ? "卸载插件"
                    : root.settingsPage === "nickname" ? "修改昵称" : "观战更新")
                    : root.hosting && root.joined
                    ? roster.count + " 人观看" +
                        (root.collapsed && call.recording.length ? "\n录制 " + call.recordingTime + " 秒" : "")
                    : root.watching ? "正在观战" : "观战"
            }
            Label {
                visible: !root.collapsed && !root.settingsOpen && call.recording.length > 0
                text: "录制 " + call.recordingTime + " 秒"
                color: "#ff8d76"
            }
            RoomIcon {
                visible: !root.hosting && !root.watching && !root.settingsOpen
                glyph: "settings"
                compactIcon: true
                text: "设置"
                onClicked: root.openSharedSettings()
            }
            SpectateButton {
                visible: root.practiceMode && !root.settingsOpen
                text: "切回房主"
                onClicked: root.returnFromPractice()
            }
            SpectateButton {
                id: shareEnd
                visible: !root.settingsOpen && call.state !== CallController.Idle
                text: root.hosting ? "结束共享" : "退出房间"
                destructive: true
                Layout.alignment: Qt.AlignVCenter
                leftPadding: root.collapsed ? 8 : 12
                rightPadding: leftPadding
                onClicked: call.leave()
            }
            RoomIcon {
                visible: !root.practiceMode && !root.settingsOpen && call.state === CallController.Idle
                glyph: "x"
                compactIcon: true
                text: "关闭"
                onClicked: root.close()
            }
            SpectateButton {
                visible: root.settingsOpen && root.settingsPage !== "update" && root.settingsPage !== "uninstall"
                    && root.settingsPage !== "nickname"
                text: "返回"
                onClicked: root.closeSettingsPage()
            }
        }
    }

    background: GamePlate {
        corner: root.settingsOpen ? 13 : 8
        flushTop: (root.hosting || root.watching) && !root.settingsOpen
        faceLight: root.settingsOpen ? "#c9252528" : "#352418"
        faceDark: root.settingsOpen ? "#d31c1b1e" : root.gameInk
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: root.hosting || root.watching ? 6 : 12
        visible: !root.settingsOpen
        spacing: 7
        clip: true

        Label {
            visible: !root.joined && root.roomNotice.length > 0
            Layout.fillWidth: true
            elide: Text.ElideRight
            textFormat: Text.PlainText
            text: root.roomNotice
            color: root.copied || root.arrivalNotice ? "#ffca80" : "#f4dec1"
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

        Flickable {
            id: controlsFlow
            visible: root.joined && (!root.collapsed || opacity > 0)
            enabled: !root.collapsed
            opacity: root.collapsed ? 0 : 1
            transform: Translate { y: (controlsFlow.opacity - 1) * 3 }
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
            onImplicitHeightChanged: if ((root.hosting || root.watching) && !root.settingsOpen) root.positionRoom()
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
                    visible: !root.hosting || root.annotationAvailable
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
                    onClicked: root.toggleMembers()
                }
                RoomIcon {
                    glyph: "message-square"
                    text: "聊天"
                    unread: call.chat.unread
                    compactIcon: true
                    toolbarAction: true
                    showHint: true
                    selected: root.chatVisible
                    enabled: root.chatAvailable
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
        ColumnLayout {
            id: membersPanel
            visible: root.joined && !root.collapsed && root.membersVisible
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 10
            Layout.rightMargin: 10
            spacing: 6
            onImplicitHeightChanged: if (visible) root.positionRoom()

            RowLayout {
                Layout.fillWidth: true
                Label {
                    visible: !root.hosting
                    text: "房间成员  " + Math.max(root.roomCount, roster.count + 1) + " / " + root.roomLimit
                    font.bold: true
                    color: root.gameGold
                }
                RoomLimitPicker { visible: root.hosting; live: true }
                Item { Layout.fillWidth: true }
                RoomIcon {
                    compactIcon: true
                    glyph: "x"
                    text: "关闭成员列表"
                    onClicked: root.membersVisible = false
                }
            }

            ListView {
                id: memberList
                readonly property int rowHeight: 44
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: Math.min(4, roster.count + 1) * rowHeight
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: call.members
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                header: RowLayout {
                    width: Math.max(0, memberList.width - 12)
                    height: memberList.rowHeight
                    spacing: 6
                    RosterIdentity {
                        Layout.fillWidth: true
                        nickname: root.roomDisplayName(call.spectatePeerId(), call.name || "我")
                        speaking: call.speaking && !call.muted
                        detail: (root.hosting ? "你 · 房主" : "你 · 观众") +
                            (call.muted ? " · 已静音" : speaking ? " · 正在发言" : "")
                    }
                    SpectateButton {
                        text: "改名"
                        Accessible.name: "修改自己的昵称"
                        onClicked: root.openNicknameEditor(call.spectatePeerId(), call.name, true)
                    }
                }
                delegate: RowLayout {
                    id: memberRow
                    required property string name
                    required property string peer
                    required property string peerId
                    readonly property string displayName: root.roomDisplayName(peerId, name || peer)
                    required property bool speaking
                    required property bool reconnecting
                    required property bool muted
                    required property bool camera
                    required property bool cameraShown
                    width: Math.max(0, memberList.width - 12)
                    height: memberList.rowHeight
                    spacing: 6

                    RosterIdentity {
                        Layout.fillWidth: true
                        nickname: memberRow.displayName
                        speaking: memberRow.speaking && !memberRow.reconnecting
                        detail: (memberRow.peerId === root.watchedPeer ? "房主" : "观众") +
                            (memberRow.reconnecting ? " · 重连中" : speaking ? " · 正在发言"
                                : memberRow.muted ? " · 已静音" : "")
                    }
                    RoomIcon {
                        visible: root.speakerAvailable && memberRow.camera && memberRow.cameraShown
                        compactIcon: true
                        glyph: "video"
                        text: "查看 " + (memberRow.displayName) + " 的摄像头"
                        onClicked: speakerDock.selectCamera(memberRow.peerId, memberRow.displayName)
                    }
                    RoomIcon {
                        visible: root.hosting
                        compactIcon: true
                        glyph: "ellipsis"
                        text: "管理 " + (memberRow.displayName)
                        onClicked: memberActions.open()
                        Menu {
                            id: memberActions
                            x: parent.width - width
                            y: -height
                            MenuItem {
                                text: "修改房内昵称"
                                visible: root.roomSupportsRenaming
                                height: visible ? implicitHeight : 0
                                onTriggered: root.openNicknameEditor(memberRow.peerId, memberRow.displayName, false)
                            }
                            MenuItem {
                                text: "移出房间"
                                onTriggered: roomSession.change("DELETE", "/members/" + memberRow.peerId)
                            }
                        }
                    }
                }
            }
            Label {
                visible: !root.hosting && roster.count === 0
                color: "#d4b696"
                text: "正在连接房主"
            }
        }
    }

    Window {
        id: viewerSurface
        objectName: "spectateViewerSurface"
        title: "观战画面"
        flags: Qt.Window | Qt.FramelessWindowHint
        color: "#120c09"
        visible: root.viewerVisible
        onClosing: event => {
            if (!root.watching || root.quitting || root.gameShutdown || root.practiceExiting)
                return
            event.accepted = false
            if (root.practiceMode) root.returnFromPractice()
            else call.leave()
        }

        VideoView {
            id: picture
            anchors.fill: parent
            upscaleClarity: preferences.textClarity
        }
        HoverHandler {
            id: pictureHover
            enabled: root.viewerVisible && !root.laserActive
            cursorShape: Qt.ArrowCursor
        }
        SpectateMarkLayer {
            id: pictureMarks
            anchors.fill: parent
            cardArt: root.cardArt
            onRequestBoardArt: ids => { if (gameArtChannel) gameArtChannel.requestPortraits(ids) }
            marks: roomMarks
            frameNow: root.viewFrame
            drawing: root.laserActive
            canInspect: preferences.inspectCards && pictureHover.hovered && root.viewerVisible &&
                !pictureMarks.monsterBoardOpen
            canInspectMonster: preferences.inspectCards && root.viewerVisible
            inspectEnchants: root.inspectEnchants
            enchantShortcutLabel: Array.from(root.enchantKeyCodes).map(root.laserKeyName).join(" + ")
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
            visible: !root.videoFrameAvailable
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

    Window {
        id: toolbarHint
        objectName: "spectateToolbarHint"
        flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowTransparentForInput | Qt.WindowDoesNotAcceptFocus
        color: "transparent"
        width: toolbarHintText.implicitWidth
        height: toolbarHintText.implicitHeight
        visible: root.toolbarHintAvailable && root.roomControlsVisible &&
            !root.settingsOpen && !root.collapsed &&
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
            toolbarAction: true
            microphoneLevel: call.muted ? 0 : call.microphoneLevel
            selected: !call.muted
            onClicked: call.muted = !call.muted
        }
        RoomIcon {
            glyph: call.camera ? "video" : "video-off"
            text: call.camera ? "关闭摄像头" : "打开摄像头"
            compactIcon: true
            toolbarAction: true
            selected: call.camera
            onClicked: call.camera = !call.camera
        }
        Rectangle {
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
            toolbarAction: true
            selected: call.recording.length > 0
            enabled: !!call.recording.length || call.sharing || root.videoFrameAvailable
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
            toolbarAction: true
            onClicked: call.showRecorded()
        }
    }

    Window {
        id: chatWindow
        objectName: "spectateChat"
        flags: Qt.Tool | Qt.FramelessWindowHint
        visible: root.roomControlsVisible && root.chatAvailable && root.chatVisible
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
            SpectateChatBody {
                id: hostChat
                chat: call.chat
                eventLog: events
                draft: root.chatDraft
                jump: root.chatJump
                error: root.chatError
                onEditDraft: message => {
                    root.chatDraft = message
                    root.chatError = ""
                }
                onSend: root.sendChat()
                sendButton: RoomIcon {
                    glyph: "send"
                    text: "发送消息"
                    compactIcon: true
                    enabled: !!root.chatDraft.trim() && root.chatDraft.length <= 500
                    onClicked: root.sendChat()
                }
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
        visible: root.roomControlsVisible && root.quickChatAvailable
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
                if (!root.joined)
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
                                root.focusSurface(quickChat)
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
        property string note: root.copied ? "房间号已复制" : root.roomNotice
        visible: root.roomControlsVisible && root.toastAvailable && (note.length > 0 || toast.opacity > 0)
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
        property string selectedPeer: ""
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
        readonly property bool localFrameAvailable: dockSelf.pictureSize.width > 0
        readonly property bool remoteFrameAvailable: dockRemote.pictureSize.width > 0
        readonly property bool toolsVisible: mode !== "tab" && (root.speakerPointerInside || (keyboardInUse && active))
        readonly property real cameraDisplayWidth: Math.min(root.gameWidth, cameraWidth)
        property var activeNames: call.speaking && !call.muted
            ? ["你"].concat(root.speakerNames) : root.speakerNames
        flags: Qt.Tool | Qt.FramelessWindowHint
        visible: root.roomControlsVisible && root.speakerAvailable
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
            selectedPeer = ""
            mode = "tab"
            if (root.joined) root.refreshMembers()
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
                    readonly property string targetPeer: root.joined && root.speakerAvailable ? speakerDock.cameraPeer : ""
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
                    source: Qt.resolvedUrl("icons/video-off.svg")
                    color: root.gameGold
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
        options: FolderDialog.DontUseNativeDialog
        acceptLabel: "选择此文件夹"
        rejectLabel: "取消"
        onAccepted: preferences.recordingFolder = selectedFolder
    }

    component SettingsPicker: SpectateSettingsPicker {
        settingsInk: root.settingsInk
        gameGold: root.gameGold
        motionEnabled: root.motionEnabled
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
        enabled: !root.opening && !roomSession.changing
        choices: [{ id: "1", name: "上限 1 人" }, { id: "2", name: "上限 2 人" },
                  { id: "3", name: "上限 3 人" }, { id: "4", name: "上限 4 人" }]
        defaultChoice: "4"
        selected: String(live ? root.roomLimit : preferences.roomLimit)
        TextMetrics { id: limitText; text: limitPicker.live ? limitPicker.displayText : "上限 4 人"; font: limitPicker.font }
        TextMetrics { id: optionText; text: "上限 4 人"; font: limitPicker.font }
        onChosen: id => root.setRoomLimit(Number(id))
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
                : root.settingsPage === "uninstall"
                  ? "退出游戏后将删除观战插件目录。请先移出保存在该目录里的个人文件。"
                  : root.settingsPage === "nickname"
                    ? (root.editingOwnNickname ? "保存后会更新你的个人昵称。" : "此昵称只在当前房间显示。")
                    : root.updateMessage
        }
        SpectateNicknameEditor {
            id: nicknameEditor
            visible: root.settingsPage === "nickname"
            pending: root.nicknamePending
            error: root.nicknameError
            motionEnabled: root.motionEnabled
            onSubmitted: nickname => root.commitMemberNickname(nickname)
            onCanceled: root.closeSettingsPage()
            onEdited: root.nicknameError = ""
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
        RowLayout {
            Layout.alignment: Qt.AlignRight
            visible: root.settingsPage === "uninstall"
            spacing: 10
            SpectateButton {
                Layout.preferredWidth: 104
                Layout.preferredHeight: 42
                font.pixelSize: 15
                text: "取消"
                onClicked: root.closeSettingsPage()
            }
            SpectateButton {
                Layout.preferredWidth: 120
                Layout.preferredHeight: 42
                font.pixelSize: 15
                destructive: true
                text: "确认卸载"
                onClicked: root.startUninstall()
            }
        }
    }

    SpectateSettingsPane {
        id: settingsPane
        anchors.fill: parent
        anchors.margins: 15
        visible: root.settingsOpen && root.settingsPage === "main"
        settingsInk: root.settingsInk
        settingsAmber: root.settingsAmber
        gameGold: root.gameGold
        motionEnabled: root.motionEnabled
        rowSpacing: root.settingsRowSpacing
        devicesListed: root.devicesListed
        hosting: root.hosting
        practiceChoices: Array.from({ length: root.practiceCreated }, (_, index) =>
            ({ id: String(index + 1), name: "虚拟观众 " + (index + 1) }))
        canAddPractice: root.practiceCreated < 3 && root.roomCount < root.roomLimit
        practiceAvailable: root.hostControlsVisible && !!root.practiceViewer
        selectedPractice: root.selectedPractice
        laserShortcut: Array.from(root.laserKeyCodes, root.laserKeyName).join(" + ")
        enchantShortcut: Array.from(root.enchantKeyCodes, root.laserKeyName).join(" + ")
        activeShortcut: root.shortcutCapture
        shortcutError: root.shortcutCaptureError
        maxGameVolume: root.maxGameVolume
        recordResolutions: root.recordResolutions
        shareResolutions: root.shareResolutions
        recordFormats: root.recordFormats
        testVersion: root.testVersion
        canCheckUpdate: !root.updateChecking && !root.updateCheckAt && !root.uninstallPending
        showUninstall: !root.practiceMode
        canUninstall: root.canUninstall
        updateMessage: root.updateMessage
        call: root.callController
        preferences: root.spectatePreferences
        nicknameStatus: root.personalNicknameStatus
        onNicknameEdited: nickname => root.queueNickname(nickname)
        onNicknameCommitted: nickname => root.saveNickname(nickname)
        onRequestNewPractice: root.openPracticeViewer(root.practiceCreated + 1)
        onSelectPractice: slot => root.selectedPractice = slot
        onShowPractice: root.openPracticeViewer(root.selectedPractice)
        onToggleShortcutCapture: kind => {
            root.shortcutCapture = root.shortcutCapture === kind ? "" : kind
            root.shortcutCaptureError = ""
        }
        onCheckUpdate: root.checkUpdate(true)
        onRequestUninstall: root.openAuxiliarySettings("uninstall")
        onChooseRecordingFolder: root.chooseRecordingDirectory()
    }
}
