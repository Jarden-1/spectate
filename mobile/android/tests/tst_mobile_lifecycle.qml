import QtQuick
import QtTest
import Ratcast.Call
import ".." as Mobile

Item {
    width: 480
    height: 300

    Item { id: dragArea; anchors.fill: parent }
    TestCase {
    name: "AndroidRoomUi"
    when: windowShown

    Component {
        id: fakeCall
        QtObject {
            property int state: CallController.Idle
            property var video
            property var preview
            property string name: "测试玩家"
            property bool deafened: true
            property real shareVolume: 0
            property real roomVoiceVolume: 0
            property bool muted: true
            property bool camera: false
            property bool sharing: false
            property bool choosing: false
            property string notice: ""
            property string shareSize: ""
            property int shareFrameRate: 0
            property int cameras: 0
            property var members: []
            function openSpectateRoom(link, host, managed) {
                state = host ? CallController.InRoom : CallController.Joining
            }
            function setSpectatePeers(peers) { state = CallController.InRoom }
            function spectatePeerId() { return "peer" }
            function annotationClock() { return 1000 }
            function copy(text) {}
            function embeddedMembers() { return [{id:'windows-peer', name:'电脑观众甲'}] }
            function stopSharing() { sharing = false }
            signal gameSoundUnavailable(string reason)
            property bool withSound: false
            function share(window, sound) { withSound = sound; choosing = true }
            function leave() { state = CallController.Idle }
        }
    }
    Component {
        id: fakeRoom
        QtObject {
            signal roomOpened(string code, string link, bool host, url annotationsUrl, string token, string directory, bool restored)
            signal requestFailed(string message)
            signal peersChanged(var peers)
            signal membershipLost(string message)
            signal closed()
            signal nicknameFinished(string name, string error)
            function saveNickname(name) {
                if (name === "保留") nicknameFinished("", "这个昵称不可用")
                else nicknameFinished(name, "")
            }
            property var lastCards: []
            property double lastFrame: 0
            function sendCards(cards, frame) { lastCards = cards; lastFrame = frame }
            property int wakes: 0
            function wake() { ++wakes }
            function restoreHost() { requestFailed("") }
            function open(code) { roomOpened(code || "QWER2345", "rats://test", !code, "", "", code ? "" : "host", false) }
            function bindPeer(peer) { peersChanged([peer]) }
            function close() { closed() }
        }
    }
    Component {
        id: fakeActions
        QtObject {
            property bool audioAvailable: true
            property bool microphoneStarting: false
            property bool wide: false
            property int limit: 0
            property bool endedOnScreenOff: false
            property bool screenAvailable: true
            property bool quitting: false
            property int backgroundMoves: 0
            property bool hosting: false
            property int permissionRequests: 0
            signal microphoneDenied()
            signal microphoneFailed(string message)
            signal hostStroke(string points, bool point, double id)
            signal hostDetailChanged(var cards, double frame)
            signal resumeSharingRequested()
            signal encoderStalled()
            signal stopSharingRequested()
            function showResumeControl(visible) {}
            signal closeRoomRequested()
            function captureStopping() { return false }
            function overlayAllowed() { return false }
            function updateOverlay(shown, code) {}
            property bool audioGranted: true
            function prepareHostMedia() { return audioGranted }
            function requestOverlay() {}
            function displayMarks(marks) {}
            function toggleMicrophone() {}
            function toggleCamera() {}
            function openGame() { return true }
            property string hostDir: ""
            function setHostDirectory(dir) { hostDir = dir }
            function setHosting(value) { hosting = value }
            function setWide(next) { wide = next }
            function setCaptureQuality(next) { limit = next }
            function toBackground() { ++backgroundMoves }
            function refreshScreenAvailable() {}
            property bool lobby: false
            property int manualChecks: 0
            function updateLobby(available, manual) {
                lobby = available
                if (manual) ++manualChecks
            }
            function markUi(step) {}
            function shareEndedOnScreenOff() { return endedOnScreenOff }
            function backgroundReport() { return "" }
            function onLeave() {}
            function requestRoomPermissions() { ++permissionRequests }
        }
    }
    Component { id: main; Mobile.Main {} }
    Component { id: inspector; Mobile.MobileCard { card: null } }
    Component {
        id: dockFixture
        Mobile.DockedTool {
            symbol: "menu"
            label: "移动"
            property int activations: 0
            onActivated: ++activations
            margins: ({left: 0, right: 0, top: 0, bottom: 0})
            onDocked: (right, verticalLevel) => {
                rightEdge = right
                level = verticalLevel
            }
        }
    }
    Component {
        id: annotations
        Mobile.WatchTools {
            width: 800
            height: 400
            picture: Qt.rect(100, 0, 600, 400)
            annotationsUrl: ""
            token: ""
        }
    }

    function newWindow() {
        return createTemporaryObject(main, null, {
            call: createTemporaryObject(fakeCall, this),
            roomSession: createTemporaryObject(fakeRoom, this),
            actions: createTemporaryObject(fakeActions, this)
        })
    }

    function test_updatesStayInLobby() {
        const page = newWindow()
        const update = findChild(page.contentItem, "checkUpdates")
        verify(page.actions.lobby && update.visible)
        update.clicked()
        compare(page.actions.manualChecks, 1)
        for (const code of ["", "QWER2345"]) {
            page.openRoom(code)
            verify(!update.visible && !page.actions.lobby)
            page.leaveRoom("")
            verify(page.actions.lobby && update.visible)
        }
    }

    function test_normalizedCodeAndNarrowLobby() {
        const page = newWindow()
        page.width = 320
        page.call.name = "很长很长的昵称".repeat(4)
        const input = findChild(page.contentItem, "roomCodeInput")
        const join = findChild(page.contentItem, "joinRoom")
        const profile = findChild(page.contentItem, "profileButton")
        tryVerify(() => profile.width <= 110)
        input.text = "qwer0O1I"
        verify(!join.enabled)
        input.text = " qwer2345 "
        verify(join.enabled)
        join.clicked()
        compare(page.code, "QWER2345")
        page.fillScreen = true
        page.leaveRoom("")
        verify(!page.fillScreen)
    }

    function test_cardsDoNotWaitForLaserPollOrCrossRooms() {
        const page = newWindow()
        page.openRoom("")
        page.call.sharing = true
        verify(!findChild(page.contentItem, "hostMarks").ready)
        page.actions.hostDetailChanged([{id: "new"}], 200)
        compare(page.roomSession.lastCards[0].id, "new")
        compare(page.roomSession.lastFrame, 200)
        page.call.sharing = false
        page.actions.hostDetailChanged([{id: "stale"}], 300)
        compare(page.roomSession.lastFrame, 200)
        page.leaveRoom("")
        page.openRoom("QWER2345")
        page.actions.hostDetailChanged([{id: "old"}], 400)
        compare(page.roomSession.lastFrame, 200)
    }

    function test_mobileFitAndCoverWithDifferentSourceRatios() {
        const page = newWindow()
        page.openRoom("QWER2345")
        const video = findChild(page.contentItem, "watchVideo")
        const theater = video.parent
        for (const dimensions of [[1920,1080],[2400,1080],[1440,1080],[1080,2400]]) {
            video.pictureSize = Qt.size(dimensions[0], dimensions[1])
            for (const fill of [false, true]) {
                page.fillScreen = fill
                const rect = theater.picture
                fuzzyCompare(rect.width / rect.height, dimensions[0] / dimensions[1], .0001)
                fuzzyCompare(rect.x + rect.width / 2, theater.width / 2, .01)
                fuzzyCompare(rect.y + rect.height / 2, theater.height / 2, .01)
                verify(fill ? (rect.width >= theater.width - .01 && rect.height >= theater.height - .01)
                            : (rect.width <= theater.width + .01 && rect.height <= theater.height + .01))
                compare(page.call.video, video)
            }
        }
    }

    function test_viewerFillsWindowAndLeaves() {
        const page = newWindow()
        verify(page)
        page.openRoom("QWER2345")
        verify(page.full)
        verify(page.actions.wide)
        const video = findChild(page.contentItem, "watchVideo")
        const menu = findChild(page.contentItem, "watchMenuButton")
        verify(video && menu)
        compare(page.call.deafened, false)
        compare(page.call.shareVolume, 1)
        compare(page.call.roomVoiceVolume, 1)
        compare(page.call.muted, true)
        verify(!page.fillScreen)
        verify(video.parent.picture.width <= page.contentItem.width &&
               video.parent.picture.height <= page.contentItem.height)
        verify(!page.watchMenuOpen)
        const before = Qt.size(video.width, video.height)
        menu.activated()
        tryCompare(page, "watchMenuOpen", true)
        compare(Qt.size(video.width, video.height), before)
        compare(video.parent.clip, true)
        for (let i = 0; i < 16; ++i) {
            page.fillScreen = i % 2 === 0
            compare(Qt.size(video.width, video.height), before)
            compare(page.call.video, video)
            if (page.fillScreen)
                verify(video.parent.picture.width >= page.contentItem.width &&
                       video.parent.picture.height >= page.contentItem.height)
        }
        tryCompare(page.actions, "permissionRequests", 1)
        page.leaveRoom("")
        verify(!page.watchMenuOpen)
        verify(!page.full)
        verify(!page.actions.wide)
        compare(page.code, "")
    }

    function test_hostDetailUsesExistingCardSnapshots() {
        const page = newWindow()
        page.openRoom("")
        page.call.sharing = true
        const marks = findChild(page.contentItem, "hostMarks")
        verify(marks)
        marks.roomUrl = "http://127.0.0.1:1/annotations"
        marks.ready = true
        const monster = {id: "android-detail-1", kind: "monster", name: "炸弹哥布林",
            tier: 0, rect: [.2, .3, .15, .15], health: 1250, details: "获得护盾"}
        const skill = {id: "android-detail-2", kind: "skill", skill: true, name: "再生",
            tier: 0, rect: [.4, .3, .15, .15], details: "获得再生"}
        page.actions.hostDetailChanged([monster, skill], 1000)
        compare(page.roomSession.lastCards[0].name, monster.name)
        compare(page.roomSession.lastCards[0].kind, "monster")
        compare(page.roomSession.lastCards[0].health, monster.health)
        compare(page.roomSession.lastCards[1].kind, "skill")
        compare(page.roomSession.lastCards[1].details, skill.details)
        page.actions.hostDetailChanged([], 2000)
        compare(page.roomSession.lastCards.length, 0)
    }

    function test_pcLaserUsesTheRoomNickname() {
        const page = newWindow()
        page.openRoom("")
        page.call.sharing = true
        const marks = findChild(page.contentItem, "hostMarks")
        verify(marks)
        marks.finishPoll({status: 200, responseText: JSON.stringify({
            selfColor: 0, cursor: 1, peers: ["windows-peer"], events: [{
                peer: "windows-peer", color: 1, stroke: 7, frame: 1000, age: 0,
                kind: "point", points: [[.4, .5]]
            }]
        })}, false)
        compare(marks.visibleMarks.length, 1)
        compare(marks.visibleMarks[0].label, "电脑观众甲")
    }

    function test_hostDiagnosticsAndStopStaySeparateFromClose() {
        const page = newWindow()
        page.width = 340
        const advice = findChild(page.contentItem, "runGameBeforeHosting")
        verify(advice && advice.visible)
        page.openRoom("")
        verify(!advice.visible)
        const row = findChild(page.contentItem, "hostQualityAndDiagnostics")
        verify(row && row.visible)
        const hd = row.children.find(button => button.text === "高清")
        const picture = row.children.find(button => button.text === "画面诊断")
        const background = row.children.find(button => button.text === "后台诊断")
        verify(hd && picture && background)
        tryVerify(() => hd.x < picture.x && picture.x < background.x)
        compare(hd.y, picture.y)
        compare(picture.y, background.y)
        page.call.sharing = true
        page.actions.stopSharingRequested()
        verify(!page.call.sharing)
        verify(page.inRoom)
        page.actions.closeRoomRequested()
        compare(page.code, "")
    }

    function test_screenEventSuspendsViewerEvenWhenActivityStaysActive() {
        const page = newWindow()
        page.openRoom("QWER2345")
        const video = findChild(page.contentItem, "watchVideo")
        compare(page.call.video, video)
        page.actions.screenAvailable = false
        verify(page.viewerSuspended)
        compare(page.call.video, video)
        verify(page.inRoom)
        page.resumeWatching()
        wait(175)
        verify(page.viewerSuspended)
        page.actions.screenAvailable = true
        tryCompare(page, "viewerSuspended", false)
        compare(page.call.video, video)

        page.actions.screenAvailable = false
        page.actions.screenAvailable = true
        page.actions.screenAvailable = false
        wait(175)
        verify(page.viewerSuspended)
        compare(page.call.video, video)
        page.actions.screenAvailable = true
        tryCompare(page, "viewerSuspended", false)
        compare(page.call.video, video)
    }

    function test_viewerPausesRenderingWithoutLeavingRoom() {
        const page = newWindow()
        page.openRoom("QWER2345")
        const video = findChild(page.contentItem, "watchVideo")
        const menu = findChild(page.contentItem, "watchMenuButton")
        menu.activated()
        tryCompare(page, "watchMenuOpen", true)
        page.suspendViewer()
        compare(page.call.video, video)
        compare(page.inRoom, true)
        verify(page.full)
        verify(!video.visible)
        tryCompare(page, "watchMenuOpen", false)
        page.resumeWatching()
        tryCompare(page, "viewerSuspended", false)
        compare(page.call.video, video)
        verify(video.visible)
    }

    function test_gameAudioIsIndependentOfMicrophone() {
        const page = newWindow()
        page.openRoom("")
        page.beginSharing()
        verify(page.call.withSound && page.call.muted)
        page.call.choosing = false
        page.call.sharing = true
        page.call.gameSoundUnavailable("声音不可用")
        compare(page.message, "声音不可用")
        verify(page.inRoom && page.call.sharing)
        page.call.sharing = false
        page.gameAudio = false
        page.beginSharing()
        verify(!page.call.withSound && page.call.muted)
        page.call.choosing = false
        page.leaveRoom("")
        page.openRoom("")
        verify(page.gameAudio)
        page.actions.audioGranted = false
        page.beginSharing()
        verify(!page.call.withSound && page.message.includes("录音权限"))
        page.call.choosing = false
        page.actions.audioAvailable = false
        page.beginSharing()
        verify(!page.call.withSound)
    }

    function test_recoveryRequiresFreshConsentAndNeverReusesIdentityAsViewer() {
        const page = newWindow()
        page.connecting = true
        page.roomSession.roomOpened("QWER2345", "rats://test", true, "", "", "host", true)
        verify(page.inRoom && page.host && page.resumeNeeded)
        verify(!page.call.sharing && !page.call.choosing && page.call.muted)
        compare(page.actions.hostDir, "host")
        page.actions.screenAvailable = false
        page.actions.screenAvailable = true
        compare(page.roomSession.wakes, 1)
        page.leaveRoom("")
        page.openRoom("QWER2345")
        compare(page.actions.hostDir, "")
        verify(!page.resumeNeeded)
    }

    function test_stallKeepsHostAndWaitsForConsent() {
        const page = newWindow()
        page.openRoom("")
        page.call.sharing = true
        page.actions.screenAvailable = false
        page.actions.encoderStalled()
        page.actions.screenAvailable = true
        verify(page.inRoom && page.resumeNeeded && !page.call.sharing && !page.call.choosing)
        compare(page.code, "QWER2345")
        page.leaveRoom("")
        page.actions.encoderStalled()
        verify(!page.resumeNeeded)
    }

    function test_hostSleepKeepsRoomAndExplainsRestart() {
        const page = newWindow()
        page.openRoom("")
        page.call.sharing = true
        page.actions.endedOnScreenOff = true
        page.call.sharing = false
        verify(page.inRoom)
        verify(page.message.includes("恢复共享"))
        verify(page.resumeNeeded)
        page.actions.resumeSharingRequested()
        tryVerify(() => page.call.choosing)
        page.call.sharing = true
        verify(!page.resumeNeeded)
        compare(page.code, "QWER2345")
    }

    function test_lockDoesNotEndValidProjectionOrRestartAfterLeave() {
        const page = newWindow()
        page.openRoom("")
        page.call.sharing = true
        page.actions.screenAvailable = false
        verify(page.call.sharing && page.sleptDuringShare)
        page.actions.screenAvailable = true
        verify(page.call.sharing && !page.resumeNeeded)
        page.call.sharing = false
        verify(page.resumeNeeded)
        page.actions.resumeSharingRequested()
        page.leaveRoom("")
        page.openRoom("")
        wait(200)
        verify(!page.call.choosing && !page.resumeNeeded)
    }

    function test_microphoneFailureKeepsViewerInRoom() {
        const page = newWindow()
        page.openRoom("QWER2345")
        const menu = findChild(page.contentItem, "watchMenuButton")
        menu.activated()
        tryCompare(page, "watchMenuOpen", true)
        page.actions.microphoneStarting = true
        page.actions.microphoneFailed("系统暂停了录音")
        compare(page.code, "QWER2345")
        compare(page.message, "系统暂停了录音")
        tryCompare(page, "watchMenuOpen", false)
    }

    function test_nicknameCanRetryAndSave() {
        const page = newWindow()
        const dialog = findChild(page.contentItem, "nicknameDialog")
        verify(dialog)
        dialog.edit(page.call.name)
        tryCompare(dialog, "visible", true)
        const field = findChild(dialog.contentItem, "nicknameField")
        verify(field)
        compare(field.text, page.call.name)
        field.text = "保留"
        dialog.submit()
        compare(dialog.errorText, "这个昵称不可用")
        verify(dialog.visible)
        field.text = "新昵称"
        dialog.submit()
        tryCompare(dialog, "visible", false)
    }

    function test_hostDefaultsToHdInEveryNewRoom() {
        const page = newWindow()
        page.openRoom("")
        verify(page.inRoom)
        compare(page.captureLimit, 1920)
        page.captureLimit = page.standardLimit
        page.beginSharing()
        compare(page.call.shareSize, "1080")
        compare(page.actions.limit, 1800)
        page.call.choosing = false
        page.beginSharing()
        compare(page.actions.limit, 1800)
        page.call.choosing = false
        page.leaveRoom("")
        page.openRoom("")
        verify(page.inRoom)
        compare(page.captureLimit, 1920)
        page.beginSharing()
        compare(page.actions.limit, 1920)
        compare(page.call.shareSize, "original")
    }

    function test_ultraOptInAndFreshRoomReset() {
        const page = newWindow()
        page.width = 320
        page.openRoom("")
        const row = findChild(page.contentItem, "hostQualityAndDiagnostics")
        const ultra = row.children.find(button => button.text === "超清")
        const hd = row.children.find(button => button.text === "高清")
        const hint = findChild(page.contentItem, "ultraHint")
        verify(hd.selected && ultra.enabled && !ultra.selected && !hint.visible)
        ultra.clicked()
        verify(ultra.selected && !hd.selected && hint.visible)
        tryVerify(() => row.children.every(b => !b.visible || (b.width >= 40 && b.x + b.width <= row.width + 1)))
        page.beginSharing()
        compare(page.actions.limit, 2560)
        compare(page.call.shareSize, "original")
        compare(page.call.shareFrameRate, 30)
        verify(!hd.enabled && !ultra.enabled)
        page.call.choosing = false
        page.call.sharing = true
        verify(!hd.enabled && !ultra.enabled)
        page.stopSharing()
        verify(ultra.enabled && ultra.selected)
        page.leaveRoom("")
        page.openRoom("")
        verify(hd.selected && !ultra.selected && !hint.visible)
        page.beginSharing()
        compare(page.actions.limit, 1920)
    }

    function test_ultraFailureAllowsHdRetry() {
        const page = newWindow()
        page.openRoom("")
        page.captureLimit = page.ultraLimit
        page.beginSharing()
        page.call.choosing = false
        tryCompare(page, "message", "已结束授权，可重新开始共享。")
        compare(page.captureLimit, 2560)
        page.beginSharing()
        page.call.choosing = false
        page.call.sharing = true
        page.call.sharing = false
        page.call.notice = "Sharing failed (Unavailable)."
        compare(page.captureLimit, 1920)
        verify(page.message.includes("切回高清"))
        page.beginSharing()
        compare(page.actions.limit, 1920)
    }

    function test_hostStartsSystemRequest() {
        const page = newWindow()
        verify(page)
        page.openRoom("")
        verify(page.host)
        page.beginSharing()
        verify(page.call.choosing)
        compare(page.actions.limit, 1920)
        compare(page.call.shareSize, "original")
        compare(page.call.shareFrameRate, 30)
        page.call.choosing = false
        tryCompare(page, "message", "已结束授权，可重新开始共享。")
        page.captureLimit = page.standardLimit
        page.beginSharing()
        compare(page.actions.limit, 1800)
        compare(page.call.shareSize, "1080")
    }

    function test_blankTapIsSilentButCardStillOpens() {
        const page = newWindow()
        page.openRoom("QWER2345")
        const video = findChild(page.contentItem, "watchVideo")
        const tools = video.parent.children.find(child => typeof child.inspectAt === "function")
        verify(tools)
        const marks = tools.children.find(child => typeof child.cardAt === "function")
        verify(marks)
        marks.cardSnapshots = [{ frame: 950, items: [{name: "水草", rect: [.4, .4, .2, .2]}] }]
        tools.inspectAt(tools.picture.width / 2, tools.picture.height / 2)
        tryVerify(() => tools.card?.name === "水草")
        tools.card = null
        marks.cardSnapshots = []
        wait(30)
        tools.inspectAt(tools.picture.width / 2, tools.picture.height / 2)
        wait(30)
        compare(tools.card, null)
        compare(page.message, "")
    }

    function test_lateSnapshotUsesTappedVideoFrame() {
        const page = newWindow()
        page.openRoom("QWER2345")
        const video = findChild(page.contentItem, "watchVideo")
        const tools = video.parent.children.find(child => typeof child.inspectAt === "function")
        const marks = tools.children.find(child => typeof child.cardAt === "function")
        tools.drawing = true
        tools.inspectAt(tools.picture.width / 2, tools.picture.height / 2)
        const item = {name: "水草", details: "治疗 20 生命值", rect: [.4, .4, .2, .2]}
        marks.cardSnapshots = [{frame: 1200, items: [item]}]
        compare(tools.card, null)
        marks.cardSnapshots = [{frame: 970, items: [item]}]
        compare(tools.card.details, item.details)
    }

    function test_marksUsePictureAndFrame() {
        const page = newWindow()
        const video = findChild(page.contentItem, "watchVideo")
        const overlay = createTemporaryObject(annotations, this, { video })
        verify(overlay)
        const marks = overlay.children.find(child => typeof child.cardAt === "function")
        verify(marks)
        marks.cardSnapshots = [{ frame: 950, items: [{ name: "水草", rect: [.2, .2, .2, .2] }] }]
        compare(marks.cardAt(Qt.point(.3, .3), overlay.frameNow()).name, "水草")
        overlay.drawing = true
        overlay.inspectAt(180, 120)
        compare(overlay.card.name, "水草")
        overlay.inspectAt(30, 120)
        compare(overlay.card, null)
        compare(marks.cardAt(Qt.point(.1, .3), overlay.frameNow()), null)
        compare(marks.cardAt(Qt.point(.3, .3), 2500), null)
        overlay.appendPoint(300, 100)
        compare(overlay.points[0][0], 0.5)
        compare(overlay.points[0][1], 0.25)
        overlay.appendPoint(-10, 100)
        compare(overlay.points.length, 1)
    }

    function test_viewerReturnsAfterRapidSleepAndReentry() {
        const page = newWindow()
        page.openRoom("QWER2345")
        const player = findChild(page.contentItem, "watchVideo")
        for (let i = 0; i < 3; ++i) {
            page.actions.screenAvailable = false
            verify(page.viewerSuspended)
            compare(page.call.video, player)
            page.actions.screenAvailable = true
            wait(30)
        }
        tryCompare(page, "viewerSuspended", false)
        verify(player.visible)
        compare(page.call.video, player)
        page.leaveRoom("")
        page.openRoom("QWER2345")
        verify(page.inRoom)
        compare(page.call.video, player)
    }

    function test_dockEdgesIgnoreHorizontalInsets() {
        const control = createTemporaryObject(dockFixture, dragArea, {
            margins: {left: 24, top: 10, right: 28, bottom: 10}
        })
        verify(control)
        compare(control.x, 0)
        control.rightEdge = true
        compare(control.x + control.width, dragArea.width)
        control.folded = true
        tryVerify(() => control.width === 27 && control.x + control.width === dragArea.width)
        control.rightEdge = false
        compare(control.x, 0)
    }

    function test_docksRetractAndWakeFromEitherEdge() {
        const page = newWindow()
        page.openRoom("QWER2345")
        const menu = findChild(page.contentItem, "watchMenuButton")
        const laser = findChild(page.contentItem, "laserButton")
        verify(menu && laser)
        compare(menu.idleDelay, 3000)
        compare(laser.idleDelay, 3000)
        menu.idleDelay = 70
        laser.idleDelay = 70
        menu.docked(false, .12)
        laser.docked(true, .50)
        menu.wake()
        laser.wake()
        tryCompare(menu, "folded", true)
        tryCompare(laser, "folded", true)
        compare(laser.rightEdge, true)
        compare(laser.y, (laser.minY + laser.maxY) / 2)
        tryCompare(menu, "width", menu.foldedWidth)
        tryCompare(laser, "width", laser.foldedWidth)

        const drag = createTemporaryObject(dockFixture, dragArea, {idleDelay: 115})
        verify(drag)
        tryCompare(drag, "width", drag.foldedWidth)
        mouseClick(dragArea, drag.x + 12, drag.y + 20)
        compare(drag.activations, 1)
        verify(!drag.folded)
        drag.selected = true
        wait(175)
        verify(!drag.folded)
        tryCompare(drag, "width", drag.expandedWidth)

        drag.selected = false
        tryCompare(drag, "width", drag.foldedWidth)
        mouseDrag(dragArea, drag.x + 12, drag.y + 20,
            Math.round(drag.maxX * .72), 90, Qt.LeftButton, Qt.NoModifier, 15)
        tryCompare(drag, "rightEdge", true)
        verify(drag.y > drag.minY)
        tryCompare(drag, "width", drag.foldedWidth)
        compare(drag.x, drag.maxX)

        mouseClick(dragArea, drag.x + 12, drag.y + 20)
        compare(drag.activations, 2)
        tryCompare(drag, "width", drag.foldedWidth)
        mouseDrag(dragArea, drag.x + 12, drag.y + 20,
            -Math.round(drag.maxX * .72), -60, Qt.LeftButton, Qt.NoModifier, 15)
        tryCompare(drag, "rightEdge", false)
        tryCompare(drag, "width", drag.foldedWidth)
        compare(drag.x, drag.minX)
        compare(drag.activations, 2)
    }

    function test_idleHostBackKeepsOpenedRoom() {
        const page = newWindow()
        page.openRoom("")
        verify(page.inRoom && page.actions.hosting)
        const originalCode = page.code
        verify(!page.call.sharing && !page.call.choosing)
        page.close()
        tryCompare(page.actions, "backgroundMoves", 1)
        compare(page.code, originalCode)
        verify(page.inRoom)
        page.leaveRoom("")
        verify(!page.actions.hosting)
        compare(page.code, "")
    }

    function test_realQuitDoesCloseAnOpenHostRoom() {
        const page = newWindow()
        page.openRoom("")
        page.actions.quitting = true
        page.close()
        compare(page.actions.backgroundMoves, 0)
        compare(page.code, "")
    }

    function test_hostCloseGoesToBackgroundDuringShare() {
        const page = newWindow()
        page.openRoom("")
        page.call.sharing = true
        page.close()
        tryCompare(page.actions, "backgroundMoves", 1)
        verify(page.call.sharing)
        verify(page.code.length > 0)
        page.call.sharing = false
        verify(page.message.includes("共享已中断"))
    }

    function test_itemCardUsesExistingDesign() {
        const page = newWindow()
        const popup = createTemporaryObject(inspector, page.contentItem)
        verify(popup)
        popup.card = { id: "seaweed", name: "水草", tier: 2, cooldown: "6.0",
                       size: "小型", types: ["水系"], heroes: ["杜丽"], active: "治疗20",
                       enchantments: [{ name: "毒素", effect: "施加中毒" }] }
        tryCompare(popup, "visible", true)
        const note = findChild(popup.contentItem, "spectateCardNote")
        verify(note)
        compare(note.cooldown, "6.0")
        verify(note.clockArt.endsWith("clock-face.png"))
        compare(findChild(note, "cardHeroName").text, "杜丽")
        compare(note.heroLabels(), "杜丽")
        const poison = note.nativeEffect("造成 12 剧毒")
        verify(poison.includes("#8be83d"))
        verify(poison.includes("/poison.png"))
        verify(note.nativeEffect("获得 2 神灵再生").includes("/regen.png"))
        verify(note.nativeEffect("相邻物品加速").includes("/haste.png"))
        const mixed = note.nativeEffect("<color=#ff0000><sprite name=Poison>12 中毒</color>并再生")
        compare(mixed.split("/poison.png").length, 2)
        verify(mixed.includes("/regen.png"))
        verify(note.nativeEffect("<color=#ff0000>再生</color>").includes("/regen.png"))
        popup.card = {name: "旧卡", heroKeys: ["Dooley", "Vanessa"], cooldown: "6.0",
                      size: "小型", types: ["水系"], active: "治疗20",
                      enchantments: [{name: "毒素", effect: "施加中毒"}]}
        compare(note.heroes, "杜丽 / 瓦妮莎")
        verify(note.nativeEffect("<sprite name=Heal>").includes("/heal.png"))
        verify(note.nativeEffect("治疗20").includes("/heal.png"))
        compare(note.chips.length, 2)
        compare(note.activeLines[0], "治疗20")
        tryVerify(() => note.preferredHeight > 70)
        popup.enchants = true
        verify(note.showEnchants)
        popup.close()
        tryCompare(popup, "visible", false)
    }
}
}
