import QtCore
import QtQuick
// Qt makes every ToolTip from this module, in the style main() names: imported
// so that it is deployed with the app (windeployqt brings what is imported).
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Qt.labs.platform as Platform
import Ratcast.Call
import Ratcast.Update
import Ratcast.Video

// One window, three faces: the start (the rat, alive — RatLogo — a name, a
// room to make or a link to join), joining, and the room. CallController says which. In the room, the
// members down the side, each by their avatar — glowing green while heard, who
// is muted or deafened, whose camera and share are on — the share watched in the middle with the cameras beside
// it, what is said in a pane on the right (on a button that counts what is
// unread), and the controls along the bottom: microphone, sound, camera,
// sharing (and, while sharing, another screen or window shown in its place),
// chat, how the call goes (a panel on a button or Ctrl+I, its quality a dot),
// the groups and friends (a drawer over the room, who asks counted), leave — round buttons of icons (icons/: Lucide's), named on hovering, red
// while they keep this side unheard or unhearing. What this side shares it sees small in a corner of the stage, which
// it drags to another or hides; while another window is in use only that small
// picture rests, saying the share goes on, unless the settings keep it playing.
// A share watched may go full screen (F, a double click): only the share, on
// black, its controls and the cursor there while the mouse moves.
// The start also says what the updater does: a new version on its way, or in
// place and to restart into (UpdatePanel). The start and the panel open the
// folder the log is kept in. The app's menu, in the start's corner and among
// the room's controls: the settings (SettingsDialog), a check for updates, a
// problem or a feature told on GitHub, and About (AboutDialog). The
// window goes to the tray, if the settings say so, as it is minimized or closed —
// the room going on — and comes back from its icon.
// Narrow — a phone held upright — the room is one column: the stage on top,
// the members under it, chat and stats over both, and the controls that do
// not fit along the bottom in a menu. On Android, Back steps out of what is
// open, and in a room leaves the app to the background, the room going on.
ApplicationWindow {
    id: root

    required property string ratcastVersion
    required property string libratsVersion
    /// From the command line: join it at once.
    required property string link
    /// From the command line: print how a call goes every so many seconds.
    required property int statsEvery
    /// Where the app keeps its identities and its log.
    required property url dataFolder
    /// Qt's version, the system and its processor: for the About dialog and
    /// a report.
    required property string systemInfo

    readonly property bool inRoom: call.state === CallController.InRoom
    readonly property bool watching: call.watching.length > 0
    /// Cameras shown: this side's, if on, and the others'.
    readonly property int cameraTiles: (call.camera ? 1 : 0) + call.cameras
    /// One column: a phone held upright, or a window as narrow.
    readonly property bool compact: root.width < 720
    /// Android's: the whole screen to share, never a window of it; no tray,
    /// no folder to open.
    readonly property bool mobile: Qt.platform.os === "android"

    /// This side's own share seen in a corner while it shares: which one
    /// (left 0, right 1; top 0, bottom 2), and whether it is shown or hidden.
    property int ownShareCorner: 2
    property bool ownShareShown: true
    /// That picture is kept going: the window in use, or, if the settings say
    /// so, at least in sight (minimized or in the tray nothing draws it).
    readonly property bool ownShareLive: root.active
        || (settingsDialog.keepSharePreview
            && root.visibility !== Window.Minimized && root.visibility !== Window.Hidden)

    /// The share watched on the whole screen, or a camera, nothing else drawn.
    property bool fullScreen: false
    /// Whose share went full screen — another's, or none, ends it — and
    /// their name, to say so.
    property string fullScreenOf: ""
    property string fullScreenName: ""
    /// Whose camera is full screen in the share's place: a member's peer id,
    /// "self" for this side's own; "" for the share.
    property string fullScreenCamera: ""
    readonly property bool cameraFullScreen: fullScreen && fullScreenCamera.length > 0
    /// The picture full screen, on a phone, turned on its side as a film is
    /// watched (main.cpp): a share, or a camera's that is wider than high.
    readonly property bool onItsSide: fullScreen
        && (!cameraFullScreen || stage.fullCameraWide)
    /// How the window was before, to go back to.
    property int windowedVisibility: Window.Windowed
    /// Said over the stage a few seconds: a share that ended full screen.
    property string stageNotice: ""
    /// How the window was shown last, to come back so from the tray.
    property int shownVisibility: Window.Windowed
    /// The tray has said once this run that the window went to it.
    property bool trayTold: false
    /// Qt quits (the tray's Quit, Back with nothing open, Android's activity
    /// gone; main.cpp sets it): the window closes for good.
    property bool quitting: false

    width: 1100
    height: 680
    visible: true
    title: Qt.application.name
    color: root.fullScreen ? "black" : "#1e1f22"
    Material.theme: Material.Dark
    Material.accent: Material.Teal
    // A language written from right to left (Arabic) turns the layout round,
    // the dialogs' and menus' too (Language sets the direction).
    LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true

    // The people one knows: up for as long as the app is.
    PeopleController {
        id: people
    }

    CallController {
        id: call
        people: people
        video: stage.video
        preview: stage.localCamera
        // Hidden, or the window not the one in use — a game played over it —
        // nothing is made for it, nor drawn: the last picture stays.
        sharePreview: stage.sharePreview
        statsEvery: root.statsEvery
    }

    // Nothing downloaded while a call needs the line.
    Updater {
        id: updater
        quiet: call.state !== CallController.Idle
    }

    required property string roomApi
    property string roomCode: ""
    property string ownerToken: ""
    property string roomError: ""
    property bool openingRoom: false

    function openNumberedRoom(code) {
        if (openingRoom || call.state !== CallController.Idle)
            return
        const normalized = code.trim().toUpperCase()
        if (code !== "" && !/^[23456789ABCDEFGHJKLMNPQRSTUVWXYZ]{8}$/.test(normalized)) {
            roomError = qsTr("Enter an eight-character room code.")
            return
        }

        const host = normalized === ""
        const request = new XMLHttpRequest()
        openingRoom = true
        roomError = ""
        request.onreadystatechange = function() {
            if (request.readyState !== XMLHttpRequest.DONE)
                return
            openingRoom = false
            if (request.status !== (host ? 201 : 200)) {
                roomError = request.status === 404 ? qsTr("Room not found.")
                                                   : qsTr("Could not reach the room service.")
                return
            }
            if (call.state !== CallController.Idle)
                return
            try {
                const room = JSON.parse(request.responseText)
                call.openSpectateRoom(room.link, host)
                if (call.state !== CallController.Idle) {
                    roomCode = host ? room.code : normalized
                    ownerToken = host ? room.ownerToken : ""
                }
            } catch (error) {
                roomError = qsTr("Invalid response from the room service.")
            }
        }
        request.open(host ? "POST" : "GET", roomApi + "/rooms" + (host ? "" : "/" + normalized))
        request.send()
    }

    Connections {
        target: call
        function onStateChanged() {
            if (call.state !== CallController.Idle)
                return
            if (root.ownerToken !== "") {
                const request = new XMLHttpRequest()
                request.open("DELETE", root.roomApi + "/rooms/" + root.roomCode)
                request.setRequestHeader("Authorization", "Bearer " + root.ownerToken)
                request.send()
            }
            root.roomCode = ""
            root.ownerToken = ""
        }
    }

    Component.onCompleted: if (root.link.length > 0) call.join(root.link)

    /// A link the system opened the app with (links.h), or one given; "" when
    /// the app was only started again: a person's asked to be a friend, a
    /// device's asked to become them first, a room's joined as one given at
    /// the start is — with a room on, its own nothing to do, another's on
    /// asking; whether it was taken.
    function openLink(link) {
        if (!root.visible)
            root.fromTray()
        if (link.length === 0)
            return true
        if (people.isDeviceLink(link)) {
            joinAsDevice.link = link
            joinAsDevice.open()
            return true
        }
        if (people.isPersonLink(link)) {
            people.add(link)
            root.showFriends()
            return true
        }
        if (call.state !== CallController.Idle) {
            if (!call.isRoomLink(link))
                return false
            if (!call.isThisRoom(link)) {
                leaveForLink.link = link
                leaveForLink.open()
            }
            return true
        }
        call.join(link)
        return true
    }

    /// The friends shown: beside the start, or, narrow, in their drawer.
    function showFriends() {
        if (root.compact && call.state === CallController.Idle)
            friendsDrawer.open()
    }

    /// The name of the member watched, as the members' list shows it.
    function watchedName() {
        return root.memberName(call.watched.name ?? "", call.watched.peer ?? "")
    }

    /// Into full screen with the share watched, or out of it, back to the
    /// window as it was.
    function setFullScreen(on) {
        if (on === root.fullScreen || (on && !root.watching))
            return
        if (on) {
            root.windowedVisibility = root.visibility
            root.fullScreenOf = call.watching
            root.fullScreenName = root.watchedName()
            root.fullScreenCamera = ""
            root.fullScreen = true
            root.showFullScreen()
            chrome.wake()
        } else {
            root.fullScreen = false
            root.fullScreenCamera = ""
            root.visibility = root.windowedVisibility
        }
    }

    /// A camera on the whole screen: a member's (`id` its peer id), or this
    /// side's own ("self"); `name` whose it is.
    function setCameraFullScreen(id, name) {
        if (root.fullScreen)
            root.setFullScreen(false)
        root.windowedVisibility = root.visibility
        root.fullScreenOf = ""
        root.fullScreenName = name
        root.fullScreenCamera = id
        root.fullScreen = true
        root.showFullScreen()
        chrome.wake()
    }

    /// The camera full screen gone (turned off, or its member left): out.
    function cameraGone(id) {
        if (root.cameraFullScreen && root.fullScreenCamera === id)
            root.setFullScreen(false)
    }

    // The share full screen ended, or another plays in its place: out, and why.
    Connections {
        target: call
        function onWatchedChanged() {
            if (root.fullScreen && call.watched.peerId === root.fullScreenOf)
                root.fullScreenName = root.watchedName()
        }
        function onWatchingChanged() {
            if (!root.fullScreen || root.cameraFullScreen || call.watching === root.fullScreenOf)
                return
            root.setFullScreen(false)
            root.stageNotice = qsTr("%1 stopped sharing").arg(root.fullScreenName)
            stageNoticeTimer.restart()
        }
    }

    // The desktop may take the window out of full screen itself. Minimized,
    // it may go to the tray (a desktop that tells: Wayland's do not).
    onVisibilityChanged: {
        if (root.fullScreen && root.visibility !== Window.FullScreen
                && root.visibility !== Window.Minimized && root.visibility !== Window.Hidden)
            root.fullScreen = false
        if (root.visibility === Window.Windowed || root.visibility === Window.Maximized
                || root.visibility === Window.FullScreen)
            root.shownVisibility = root.visibility
        if (root.visibility === Window.Minimized && settingsDialog.minimizeToTray && tray.available)
            Qt.callLater(root.toTray)
    }

    onClosing: close => {
        if (root.mobile && !root.quitting && root.stepBack()) {
            close.accepted = false
            return
        }
        if (settingsDialog.closeToTray && tray.available && !root.quitting) {
            close.accepted = false
            root.toTray()
        }
    }

    /// The app sent to the background (main.cpp: Android's activity behind).
    signal toBackground()

    /// Android's Back: out of the groups and friends, a room's link being
    /// typed on the start, full screen, the chat
    /// or the stats, if open; in a room, the app to the background, the room
    /// going on. False when there is nothing to step out of: the app goes.
    function stepBack() {
        if (friendsDrawer.opened)
            friendsDrawer.close()
        else if (startPage.roomCodeOpen && call.state === CallController.Idle)
            startPage.dismissRoomCode()
        else if (root.fullScreen)
            root.setFullScreen(false)
        else if (chatPane.shown)
            chatPane.shown = false
        else if (stats.shown)
            stats.shown = false
        else if (call.state !== CallController.Idle)
            root.toBackground()
        else
            return false
        return true
    }

    Shortcut {
        sequence: "Back"
        enabled: root.mobile
        onActivated: if (!root.stepBack()) Qt.quit()
    }

    /// The window hidden, its icon in the tray: the room goes on.
    function toTray() {
        root.hide()
        if (root.trayTold)
            return
        root.trayTold = true
        tray.showMessage("ratcast", root.inRoom ? qsTr("Still in the room, here in the tray.")
                                                : qsTr("Still here, in the tray."))
    }

    /// Back from the tray, as it was shown.
    function fromTray() {
        root.visibility = root.shownVisibility
        root.raise()
        root.requestActivate()
    }

    Platform.SystemTrayIcon {
        id: tray
        visible: available && (settingsDialog.minimizeToTray || settingsDialog.closeToTray)
        icon.source: "qrc:/ratcast/ratcast.png"
        tooltip: root.inRoom ? qsTr("ratcast: in a room") : "ratcast"
        onActivated: reason => {
            if (reason !== Platform.SystemTrayIcon.Context)
                root.fromTray()
        }

        menu: Platform.Menu {
            Platform.MenuItem {
                text: qsTr("Show ratcast")
                onTriggered: root.fromTray()
            }
            Platform.MenuItem {
                text: call.muted ? qsTr("Unmute") : qsTr("Mute")
                visible: root.inRoom
                onTriggered: call.muted = !call.muted
            }
            Platform.MenuItem {
                text: qsTr("Leave the room")
                visible: root.inRoom
                onTriggered: call.leave()
            }
            Platform.MenuSeparator {}
            Platform.MenuItem {
                text: qsTr("Quit")
                onTriggered: Qt.quit()
            }
        }
    }

    SettingsDialog {
        id: settingsDialog
        call: call
        people: people
        trayAvailable: tray.available
        // Wayland does not tell a window it was minimized.
        minimizedKnown: Qt.platform.pluginName !== "wayland"
    }

    AboutDialog {
        id: aboutDialog
        updater: updater
        call: call
        ratcastVersion: root.ratcastVersion
        libratsVersion: root.libratsVersion
        systemInfo: root.systemInfo
    }

    /// The About dialog, a check for a newer version under way in it.
    function checkForUpdates() {
        aboutDialog.open()
        if (updater.supported && updater.state === Updater.Idle)
            updater.check()
    }

    /// A new issue on GitHub, in the browser: a problem told (`feature`
    /// false) or a feature asked for, what to say laid out and the versions
    /// under it.
    function reportIssue(feature) {
        let body = feature
            ? qsTr("**What would you like ratcast to do?**\n\n\n**What would it help you with?**\n\n")
            : qsTr("**What happened?**\n\n\n**What did you expect to happen?**\n\n\n**How can it be made to happen again?**\n1. \n\n")
        if (!feature && !root.mobile)
            body += qsTr("**The log**, if you are willing to share it: drag ratcast.log here, from the folder the menu's \"Open log folder\" opens.\n\n")
        body += "---\n" + aboutDialog.versions + "\n"
        Qt.openUrlExternally(updater.repository + "/issues/new?labels="
                             + (feature ? "enhancement" : "bug") + "&body=" + encodeURIComponent(body))
    }

    // The app's own menu, from the start and from the room: the settings, a
    // newer version, a problem told or a feature asked for on GitHub, and
    // what this ratcast is.
    DesktopFittedMenu {
        windowWidth: root.width
        id: appMenu

        // An item hidden takes no room.
        component AppMenuItem: MenuItem {
            height: visible ? implicitHeight : 0
        }

        AppMenuItem {
            text: qsTr("Settings")
            icon.source: "icons/settings.svg"
            onTriggered: settingsDialog.open()
        }
        AppMenuItem {
            text: updater.state === Updater.Installed
                  ? qsTr("Version %1 is ready").arg(updater.version) : qsTr("Check for updates")
            icon.source: "icons/refresh-cw.svg"
            onTriggered: root.checkForUpdates()
        }
        AppMenuItem {
            text: qsTr("Open log folder")
            icon.source: "icons/folder-open.svg"
            visible: !root.mobile
            onTriggered: Qt.openUrlExternally(root.dataFolder)
        }
        MenuSeparator {}
        AppMenuItem {
            text: qsTr("Report a problem")
            icon.source: "icons/bug.svg"
            onTriggered: root.reportIssue(false)
        }
        AppMenuItem {
            text: qsTr("Suggest a feature")
            icon.source: "icons/lightbulb.svg"
            onTriggered: root.reportIssue(true)
        }
        MenuSeparator {}
        AppMenuItem {
            text: qsTr("About ratcast")
            icon.source: "icons/info.svg"
            onTriggered: aboutDialog.open()
        }
    }

    // Another device opened this person's device link: it may become them.
    Dialog {

        title: qsTr("A device asks to become you")
        modal: true
        anchors.centerIn: Overlay.overlay
        width: Math.min(root.width - 48, 420)
        visible: people.deviceAsking.length > 0
        closePolicy: Popup.NoAutoClose

        Label {
            width: parent.width
            text: qsTr("“%1” opened your device link. Allowed, it gets your key and your friends, and is you from then on.")
                      .arg(people.deviceAsking)
            wrapMode: Text.Wrap
        }
        footer: DialogButtonBox {
            Button {
                text: qsTr("Allow")
                icon.source: "icons/check.svg"
                highlighted: true
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            }
            Button {
                text: qsTr("Refuse")
                flat: true
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            }
        }
        onAccepted: people.allowDevice(true)
        onRejected: people.allowDevice(false)
    }

    // A friend rings: answered, their room joined (this one left); the first
    // of several, the others after.
    Dialog {
        id: ringDialog

        readonly property var ring: people.rings.length > 0 ? people.rings[0] : null

        title: qsTr("%1 is calling").arg(ring && ring.name.length > 0 ? ring.name : qsTr("Someone"))
        modal: true
        anchors.centerIn: Overlay.overlay
        width: Math.min(root.width - 48, 420)
        visible: ring !== null
        closePolicy: Popup.NoAutoClose
        onVisibleChanged: if (visible) root.alert(0)

        Label {
            width: parent.width
            // To a group's room: a member of the group from then on.
            text: ringDialog.ring === null ? ""
                : ringDialog.ring.group.length > 0
                    ? (call.state === CallController.Idle
                        ? qsTr("Answer to join the group %1 and its room.")
                        : qsTr("Answer to leave this room and join the group %1 in its room."))
                          .arg(ringDialog.ring.group)
                : call.state === CallController.Idle
                    ? qsTr("Answer to join their room.")
                    : qsTr("Answer to leave this room and join theirs.")
            wrapMode: Text.Wrap
        }
        footer: DialogButtonBox {
            Button {
                text: qsTr("Answer")
                icon.source: "icons/phone.svg"
                highlighted: true
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            }
            Button {
                text: qsTr("Decline")
                icon.source: "icons/phone-off.svg"
                flat: true
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            }
        }
        onAccepted: if (ring) call.acceptRing(ring.id)
        onRejected: if (ring) people.answerRing(ring.id, false)
    }

    // An image of the chat, seen whole.
    ImageViewer {
        id: imageViewer
        call: call
    }

    // Files dropped anywhere on the room go with the next message: the chat
    // opened on them.
    DropArea {
        id: fileDrop
        anchors.fill: parent
        z: 100
        enabled: root.inRoom
        onEntered: drag => drag.accepted = drag.hasUrls
        onDropped: drop => {
            if (!drop.hasUrls)
                return
            call.attachFiles(drop.urls)
            chatPane.shown = true
            drop.accept(Qt.CopyAction)
        }

        Rectangle {
            anchors.fill: parent
            visible: fileDrop.containsDrag
            color: Qt.rgba(0, 0, 0, 0.6)
            border.width: 3
            border.color: Material.accent

            ColumnLayout {
                anchors.centerIn: parent
                spacing: 12

                DesktopGlyph {
                    Layout.alignment: Qt.AlignHCenter
                    glyph: "paperclip"
                    sourceSize: Qt.size(48, 48)
                    color: Material.accent
                    opacity: 1
                }
                Label {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("Drop to send in the chat")
                    font.pixelSize: 20
                    font.bold: true
                }
            }
        }
    }

    DesktopNotices {
        overlay: Overlay.overlay
        windowWidth: root.width
        mobile: root.mobile
        contacts: people
        controller: call
        onJoinGroupRequested: group => {
            if (!root.visible) root.fromTray()
            call.enter(group)
        }
        onAlertRequested: text => {
            root.alert(0)
            if (tray.visible && !root.visible) tray.showMessage("ratcast", text)
        }
    }

    // A link to another room opened while in one: only on asking is this one
    // left for it, a share going on here perhaps.
    Dialog {
        id: leaveForLink

        property string link

        title: qsTr("Leave this room?")
        modal: true
        anchors.centerIn: Overlay.overlay
        width: Math.min(root.width - 48, 420)

        Label {
            width: parent.width
            text: qsTr("The link leads to another room. Leave this one and join it?")
            wrapMode: Text.Wrap
        }
        footer: DialogButtonBox {
            Button {
                text: qsTr("Leave and join")
                icon.source: "icons/log-in.svg"
                highlighted: true
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            }
            Button {
                text: qsTr("Stay")
                flat: true
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            }
        }
        onAccepted: call.joinInstead(link)
    }

    // A device link opened here: this device becomes its person, if they say yes.
    Dialog {
        id: joinAsDevice

        property string link

        title: qsTr("Become this person on this device?")
        modal: true
        anchors.centerIn: Overlay.overlay
        width: Math.min(root.width - 48, 420)

        Label {
            width: parent.width
            text: qsTr("This device asks the one that made the link. Once it says yes, this device has that person's key and friends in place of its own.")
            wrapMode: Text.Wrap
        }
        footer: DialogButtonBox {
            Button {
                text: qsTr("Ask")
                icon.source: "icons/smartphone.svg"
                highlighted: true
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            }
            Button {
                text: qsTr("Cancel")
                flat: true
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            }
        }
        onAccepted: if (people.joinAsDevice(link)) root.showFriends()
    }

    DesktopScreenChooser {
        screens: call.screenChoices
        width: Math.min(root.width - 48, 560)
        onChoiceSubmitted: index => call.chooseScreen(index)
    }

    /// The name of the group of `id` (hex), or, until a member says it, its tag.
    function groupName(id) {
        const group = people.groups.find(g => g.id === id)
        if (!group)
            return qsTr("Room")
        return group.name.length > 0 ? group.name : qsTr("A group %1").arg(group.tag)
    }

    // The groups and the friends in a drawer of their own: narrow, over the
    // start; in a room, over its side, what is watched going on undimmed.
    // Whichever room is entered or left, it is out of the way.
    Drawer {
        id: friendsDrawer

        edge: Qt.RightEdge
        width: root.compact ? root.width : 360
        height: root.height
        interactive: root.compact && call.state === CallController.Idle
        dim: !root.inRoom

        Connections {
            target: call
            function onStateChanged() {
                friendsDrawer.close()
            }
        }

        ScrollView {
            anchors.fill: parent
            anchors.margins: 16
            contentWidth: availableWidth

            PeoplePanel {
                width: parent.width
                people: people
                call: call
            }
        }
        ToolButton {
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.margins: 8
            display: AbstractButton.IconOnly
            icon.source: "icons/x.svg"
            onClicked: friendsDrawer.close()
        }
    }

    Timer {
        id: stageNoticeTimer
        interval: 5000
        onTriggered: root.stageNotice = ""
    }

    // What is kept from one run to the next; the devices, by the controller.
    Settings {
        property alias name: call.name
        property alias server: call.server
        property alias shareVolume: call.shareVolume
        property alias ownShareCorner: root.ownShareCorner
        property alias ownShareShown: root.ownShareShown
    }
    Settings {
        category: "window"
        property alias minimizeToTray: settingsDialog.minimizeToTray
        property alias closeToTray: settingsDialog.closeToTray
        property alias keepSharePreview: settingsDialog.keepSharePreview
    }

    /// What a member is called: its own name, or, until it says one, a
    /// stranger with its short id.
    function memberName(name, peer) {
        return name.length > 0 ? name : qsTr("Someone %1").arg(peer)
    }

    /// A quality as a colour: "good", "fair", "poor", or none yet.
    /// `seconds` as a clock reads them: "4:07", "1:02:09".
    function clockTime(seconds) {
        const h = Math.floor(seconds / 3600)
        const m = Math.floor(seconds / 60) % 60
        const s = seconds % 60
        const two = n => (n < 10 ? "0" : "") + n
        return h > 0 ? h + ":" + two(m) + ":" + two(s) : m + ":" + two(s)
    }

    function qualityColor(quality) {
        switch (quality) {
        case "good": return Material.color(Material.Green)
        case "fair": return Material.color(Material.Amber)
        case "poor": return Material.color(Material.Red)
        default: return "#4e5058"
        }
    }

    RoundButton {
        id: startMenuButton

        anchors.left: parent.left
        anchors.top: parent.top
        anchors.margins: 8
        z: 1  // over the start, which scrolls under it
        visible: call.state === CallController.Idle
        flat: true
        icon.source: "icons/menu.svg"
        icon.width: 22
        icon.height: 22
        ToolTip.visible: hovered
        ToolTip.text: qsTr("Menu")
        ToolTip.delay: 300
        onClicked: appMenu.popup(startMenuButton, 0, startMenuButton.height)

        DesktopStatusDot {
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 6
            visible: updater.state === Updater.Installed
            color: Material.accent
        }
    }

    // Narrow, the groups and the friends a drawer away, from the other corner;
    // a dot while someone asks to be a friend.
    RoundButton {
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 8
        z: 1  // over the start, which scrolls under it
        visible: call.state === CallController.Idle && root.compact
        flat: true
        icon.source: "icons/users.svg"
        icon.width: 22
        icon.height: 22
        ToolTip.visible: hovered
        ToolTip.text: people.asking > 0 ? qsTr("Groups and friends (%1 asking)").arg(people.asking)
                                        : qsTr("Groups and friends")
        ToolTip.delay: 300
        onClicked: friendsDrawer.open()

        DesktopStatusDot {
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 6
            visible: people.asking > 0
            color: Material.accent
        }
    }

    // Wide, the friends beside the start.
    Pane {
        id: friendsPane

        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: 320
        visible: call.state === CallController.Idle && !root.compact
        Material.elevation: 2

        ScrollView {
            anchors.fill: parent
            contentWidth: availableWidth

            PeoplePanel {
                width: parent.width
                people: people
                call: call
            }
        }
    }

    DesktopStartPage {
        id: startPage
        anchors.fill: parent
        anchors.rightMargin: friendsPane.visible ? friendsPane.width : 0
        visible: call.state === CallController.Idle
        profileName: people.name
        profileTag: people.tag
        roomNotice: root.roomError || call.notice
        recentRooms: call.recentRooms
        ratcastVersion: root.ratcastVersion
        libratsVersion: root.libratsVersion
        animateLogo: root.visibility !== Window.Minimized && root.visibility !== Window.Hidden
        updateSource: updater
        onNameEdited: name => people.name = name
        onRoomCodeRequested: code => root.openNumberedRoom(code)
        onRecentRoomRequested: link => root.openLink(link)
        onForgetRoomRequested: link => call.forgetRoom(link)
        onAboutRequested: aboutDialog.open()
    }

    // ── Joining ─────────────────────────────────────────────────────────────

    // The rat sending its signal while the room is looked for.
    ColumnLayout {
        anchors.centerIn: parent
        spacing: 12
        visible: call.state === CallController.Joining

        RatLogo {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: Math.min(root.width - 48, 260)
            Layout.preferredHeight: Layout.preferredWidth * implicitHeight / implicitWidth
            running: parent.visible
        }
        Label {
            Layout.alignment: Qt.AlignHCenter
            text: qsTr("Joining the room…")
        }
        Button {
            Layout.alignment: Qt.AlignHCenter
            text: qsTr("Cancel")
            icon.source: "icons/x.svg"
            flat: true
            onClicked: call.leave()
        }
    }

    // ── The room ────────────────────────────────────────────────────────────

    DesktopRoomSidebar {
        id: side
        anchors.left: parent.left
        anchors.top: root.compact ? stage.bottom : parent.top
        anchors.bottom: controls.top
        width: root.compact ? parent.width : 280
        visible: root.inRoom && !root.fullScreen
        windowWidth: root.width
        roomCode: root.roomCode
        roomError: root.roomError
        groupTitle: root.groupName(call.group)
        controller: call
        contacts: people
        memberName: (name, peer) => root.memberName(name, peer)
    }

    DesktopCallStage {
        id: stage
        anchors.left: root.fullScreen || root.compact ? parent.left : side.right
        anchors.right: chatPane.visible && !root.compact ? chatPane.left : parent.right
        anchors.top: parent.top
        anchors.margins: root.fullScreen ? 0 : 12
        visible: root.inRoom
        controlsTop: controls.y
        controller: call
        compact: root.compact
        mobile: root.mobile
        watching: root.watching
        fullScreen: root.fullScreen
        cameraFullScreen: root.cameraFullScreen
        fullScreenCamera: root.fullScreenCamera
        cameraTiles: root.cameraTiles
        notice: root.stageNotice
        chromeShown: chrome.shown
        ownShareCorner: root.ownShareCorner
        ownShareShown: root.ownShareShown
        ownShareLive: root.ownShareLive
        memberName: (name, peer) => root.memberName(name, peer)
        onFullScreenRequested: enabled => root.setFullScreen(enabled)
        onCameraFullScreenRequested: (id, name) => root.setCameraFullScreen(id, name)
        onCameraGone: id => root.cameraGone(id)
        onChromeWakeRequested: chrome.wake()
        onOwnShareCornerRequested: corner => root.ownShareCorner = corner
        onOwnShareVisibilityRequested: shown => root.ownShareShown = shown
    }

    DesktopQualityPane {
        id: stats
        anchors.left: root.compact ? parent.left : stage.left
        anchors.top: root.compact ? parent.top : stage.top
        anchors.margins: 8
        width: root.compact ? parent.width - 16 : Math.min(420, stage.width - 16)
        height: Math.min(implicitHeight, (root.compact ? controls.y : stage.height) - 16)
        visible: root.inRoom && shown
        readings: call.stats
        showLogFolder: !root.mobile
        qualityColor: quality => root.qualityColor(quality)
        onLogFolderRequested: Qt.openUrlExternally(root.dataFolder)
    }

    DesktopChatPane {
        id: chatPane
        // Narrow, over all of the room but its controls.
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: controls.top
        width: root.compact ? parent.width : 320
        visible: root.inRoom && !root.fullScreen && shown
        controller: call
        mobile: root.mobile
        windowActive: root.active
        memberName: (name, peer) => root.memberName(name, peer)
        onImageRequested: file => imageViewer.show(file)
    }

    Shortcut {
        sequence: "Ctrl+I"
        enabled: root.inRoom
        onActivated: stats.shown = !stats.shown
    }
    Shortcut {
        sequence: "F"
        enabled: root.inRoom && (root.watching || root.fullScreen)
        onActivated: root.setFullScreen(!root.fullScreen)
    }
    Shortcut {
        sequence: "Escape"
        enabled: root.fullScreen
        onActivated: root.setFullScreen(false)
    }

    DesktopCallControls {
        id: controls
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        visible: root.inRoom && !root.fullScreen
        controller: call
        compact: root.compact
        mobile: root.mobile
        windowWidth: root.width
        windowColor: root.color
        statsShown: stats.shown
        chatShown: chatPane.shown
        friendsShown: friendsDrawer.visible
        friendRequests: people.asking
        updateInstalled: updater.state === Updater.Installed
        updateVersion: updater.version
        clockTime: seconds => root.clockTime(seconds)
        qualityColor: quality => root.qualityColor(quality)
        onStatsRequested: shown => stats.shown = shown
        onChatRequested: chatPane.shown = !chatPane.shown
        onFriendsRequested: friendsDrawer.open()
        onSettingsRequested: settingsDialog.open()
        onUpdatesRequested: root.checkForUpdates()
        onReportRequested: feature => root.reportIssue(feature)
        onAboutRequested: aboutDialog.open()
    }

    DesktopFullscreenControls {
        id: chrome
        anchors.fill: parent
        controller: call
        fullScreen: root.fullScreen
        cameraFullScreen: root.cameraFullScreen
        fullScreenCamera: root.fullScreenCamera
        fullScreenName: root.fullScreenName
        windowColor: root.color
        qualityColor: quality => root.qualityColor(quality)
        onReturnRequested: root.setFullScreen(false)
    }
}
