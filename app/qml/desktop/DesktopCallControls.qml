import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Ratcast.Call

Pane {
    id: controls
    required property CallController controller
    required property bool compact
    required property bool mobile
    required property real windowWidth
    required property color windowColor
    required property bool statsShown
    required property bool chatShown
    required property bool friendsShown
    required property int friendRequests
    required property bool updateInstalled
    required property string updateVersion
    required property var clockTime
    required property var qualityColor

    signal statsRequested(bool shown)
    signal chatRequested()
    signal friendsRequested()
    signal settingsRequested()
    signal updatesRequested()
    signal reportRequested(bool feature)
    signal aboutRequested()

    component CallButton: DesktopCallButton { statusBorder: controls.windowColor }

    Material.elevation: 4

    RowLayout {
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 6

        CallButton {
            text: controls.controller.muted ? qsTranslate("Main", "Unmute") : qsTranslate("Main", "Mute")
            tip: controls.controller.muted ? qsTranslate("Main", "Unmute: the others hear you again")
                            : qsTranslate("Main", "Mute: the others do not hear you")
            iconName: controls.controller.muted ? "mic-off" : "mic"
            alarm: controls.controller.muted
            onClicked: controls.controller.muted = !controls.controller.muted
        }
        CallButton {
            text: controls.controller.deafened ? qsTranslate("Main", "Undeafen") : qsTranslate("Main", "Deafen")
            tip: controls.controller.deafened ? qsTranslate("Main", "Undeafen: hear the others, and be heard")
                               : qsTranslate("Main", "Deafen: you hear nobody, and nobody hears you")
            iconName: controls.controller.deafened ? "headphone-off" : "headphones"
            visible: !controls.compact
            alarm: controls.controller.deafened
            onClicked: controls.controller.deafened = !controls.controller.deafened
        }
        CallButton {
            text: controls.controller.camera ? qsTranslate("Main", "Camera off") : qsTranslate("Main", "Camera")
            tip: controls.controller.camera ? qsTranslate("Main", "Turn the camera off") : qsTranslate("Main", "Turn the camera on")
            iconName: controls.controller.camera ? "video" : "video-off"
            visible: !controls.compact
            highlighted: controls.controller.camera
            onClicked: controls.controller.camera = !controls.controller.camera
        }
        CallButton {
            visible: !controls.compact
            text: controls.controller.choosing ? qsTranslate("Main", "Choosing…")
                                : controls.controller.sharing ? qsTranslate("Main", "Sharing") : qsTranslate("Main", "Share")
            tip: controls.controller.choosing ? qsTranslate("Main", "Choosing what to share: click to call it off")
                               : controls.controller.sharing ? qsTranslate("Main", "Sharing: show another, or stop")
                                              : qsTranslate("Main", "Share a screen or a window")
            iconName: controls.controller.choosing ? "loader-circle" : "screen-share"
            highlighted: controls.controller.sharing || controls.controller.choosing
            // The dialog open: called off, a share going on as it was.
            onClicked: controls.controller.choosing ? controls.controller.stopSharing()
                                     : controls.controller.sharing ? sharingMenu.open() : shareMenu.open()

            Menu {
                id: shareMenu
                y: -height

                MenuItem {
                    text: qsTranslate("Main", "A screen")
                    icon.source: "../icons/monitor.svg"
                    onTriggered: controls.controller.share(false, withSound.checked)
                }
                MenuItem {
                    text: qsTranslate("Main", "A window")
                    icon.source: "../icons/app-window.svg"
                    visible: !controls.mobile
                    height: visible ? implicitHeight : 0
                    onTriggered: controls.controller.share(true, withSound.checked)
                }
                MenuSeparator {}
                MenuItem {
                    id: withSound
                    text: qsTranslate("Main", "With its sound")
                    checkable: true
                    checked: true
                }
            }
            // Sharing: another in place of what is, the others watching
            // on, the sound as it is.
            Menu {
                id: sharingMenu
                y: -height

                MenuItem {
                    text: qsTranslate("Main", "Show another screen")
                    icon.source: "../icons/monitor.svg"
                    onTriggered: controls.controller.share(false, false)
                }
                MenuItem {
                    text: qsTranslate("Main", "Show another window")
                    icon.source: "../icons/app-window.svg"
                    visible: !controls.mobile
                    height: visible ? implicitHeight : 0
                    onTriggered: controls.controller.share(true, false)
                }
                MenuSeparator {}
                MenuItem {
                    text: qsTranslate("Main", "Stop sharing")
                    icon.source: "../icons/screen-share-off.svg"
                    onTriggered: controls.controller.stopSharing()
                }
            }
        }
        // The room into a file: the pictures with the sound, as a
        // recording of the screen keeps them, or the sound alone; red
        // while it goes, its time beside it.
        CallButton {
            visible: !controls.compact
            text: controls.controller.recording.length > 0 ? qsTranslate("Main", "Stop recording") : qsTranslate("Main", "Record")
            tip: controls.controller.recording.length > 0
                 ? qsTranslate("Main", "Recording, %1 so far: click to stop").arg(controls.controller.recordingSize)
                 : qsTranslate("Main", "Record the room into a file")
            iconName: controls.controller.recording.length > 0 ? "square" : "circle-dot"
            alarm: controls.controller.recording.length > 0
            onClicked: controls.controller.recording.length > 0 ? controls.controller.stopRecording() : recordMenu.open()

            Menu {
                id: recordMenu
                y: -height

                // Pictures only where there are some: shared, or watched.
                MenuItem {
                    text: qsTranslate("Main", "Video with sound")
                    icon.source: "../icons/video.svg"
                    enabled: controls.controller.sharing || controls.controller.watching.length > 0
                    onTriggered: controls.controller.startRecording(true)
                }
                MenuItem {
                    text: qsTranslate("Main", "Sound only")
                    icon.source: "../icons/audio-lines.svg"
                    onTriggered: controls.controller.startRecording(false)
                }
            }
        }
        Label {
            visible: controls.controller.recording.length > 0
            text: controls.clockTime(controls.controller.recordingTime)
            font.features: { "tnum": 1 }
            color: Material.color(Material.Red)
        }
        // How the call goes, its quality the dot in the corner; why, on
        // hovering.
        CallButton {
            Layout.leftMargin: 8
            text: qsTranslate("Main", "Stats")
            tip: qsTranslate("Main", "How the call goes (Ctrl+I)")
                 + (controls.controller.quality.length === 0 ? ""
                    : controls.controller.qualityReason.length > 0 ? "\n" + controls.controller.quality + ": " + controls.controller.qualityReason
                                                    : "\n" + controls.controller.quality)
            iconName: "activity"
            visible: !controls.compact
            highlighted: controls.statsShown
            dot: controls.qualityColor(controls.controller.quality)
            onClicked: controls.statsRequested(!controls.statsShown)
        }
        CallButton {
            text: qsTranslate("Main", "Chat")
            iconName: "message-square"
            highlighted: controls.chatShown
            count: controls.controller.chat.unread
            onClicked: controls.chatRequested()
        }
        // Those known, within reach in a room; who asks counted.
        CallButton {
            text: qsTranslate("Main", "Groups and friends")
            iconName: "users"
            highlighted: controls.friendsShown
            count: controls.friendRequests
            onClicked: controls.friendsRequested()
        }
        // The settings and the rest of the app's menu; a dot for a
        // newer version in place.
        CallButton {
            id: roomMenuButton
            text: qsTranslate("Main", "Menu")
            tip: qsTranslate("Main", "Settings, updates, help")
            iconName: "menu"
            visible: !controls.compact
            dot: controls.updateInstalled ? Material.accent : "transparent"
            onClicked: appMenu.popup(roomMenuButton, roomMenuButton.width - appMenu.width,
                                     -appMenu.height)
        }
        // Narrow, what does not fit; the call's quality in its corner.
        CallButton {
            text: qsTranslate("Main", "More")
            iconName: "ellipsis"
            visible: controls.compact
            dot: controls.qualityColor(controls.controller.quality)
            onClicked: moreMenu.open()

            DesktopFittedMenu {
                    windowWidth: controls.windowWidth
                id: moreMenu
                x: parent.width - width
                y: -height
                // The cameras there are, for the one to switch to.
                onAboutToShow: if (controls.controller.camera) controls.controller.listDevices()

                // An item hidden takes no room.
                component MoreItem: MenuItem {
                    height: visible ? implicitHeight : 0
                }

                MoreItem {
                    text: controls.controller.deafened ? qsTranslate("Main", "Undeafen") : qsTranslate("Main", "Deafen")
                    icon.source: controls.controller.deafened ? "../icons/headphones.svg" : "../icons/headphone-off.svg"
                    onTriggered: controls.controller.deafened = !controls.controller.deafened
                }
                MoreItem {
                    text: controls.controller.camera ? qsTranslate("Main", "Camera off") : qsTranslate("Main", "Camera")
                    icon.source: controls.controller.camera ? "../icons/video-off.svg" : "../icons/video.svg"
                    onTriggered: controls.controller.camera = !controls.controller.camera
                }
                // The next of those listed: a phone's front and back.
                MoreItem {
                    text: qsTranslate("Main", "Switch camera")
                    icon.source: "../icons/switch-camera.svg"
                    visible: controls.controller.camera && controls.controller.cameraDevices.length > 1
                    onTriggered: {
                        const listed = controls.controller.cameraDevices
                        const at = listed.findIndex(d => d.id === controls.controller.cameraDevice)
                        controls.controller.cameraDevice = listed[(Math.max(at, 0) + 1) % listed.length].id
                    }
                }
                MoreItem {
                    text: controls.mobile ? qsTranslate("Main", "Share the screen") : qsTranslate("Main", "Share a screen")
                    icon.source: controls.mobile ? "../icons/screen-share.svg" : "../icons/monitor.svg"
                    visible: !controls.controller.sharing && !controls.controller.choosing
                    onTriggered: controls.controller.share(false, true)
                }
                MoreItem {
                    text: qsTranslate("Main", "Share a window")
                    icon.source: "../icons/app-window.svg"
                    visible: !controls.mobile && !controls.controller.sharing && !controls.controller.choosing
                    onTriggered: controls.controller.share(true, true)
                }
                MoreItem {
                    text: qsTranslate("Main", "Show another screen")
                    icon.source: "../icons/monitor.svg"
                    visible: !controls.mobile && controls.controller.sharing && !controls.controller.choosing
                    onTriggered: controls.controller.share(false, false)
                }
                MoreItem {
                    text: qsTranslate("Main", "Show another window")
                    icon.source: "../icons/app-window.svg"
                    visible: !controls.mobile && controls.controller.sharing && !controls.controller.choosing
                    onTriggered: controls.controller.share(true, false)
                }
                MoreItem {
                    text: controls.controller.choosing ? qsTranslate("Main", "Call off choosing") : qsTranslate("Main", "Stop sharing")
                    icon.source: "../icons/screen-share-off.svg"
                    visible: controls.controller.sharing || controls.controller.choosing
                    onTriggered: controls.controller.stopSharing()
                }
                MoreItem {
                    text: qsTranslate("Main", "Record video with sound")
                    icon.source: "../icons/circle-dot.svg"
                    visible: controls.controller.recording.length === 0
                             && (controls.controller.sharing || controls.controller.watching.length > 0)
                    onTriggered: controls.controller.startRecording(true)
                }
                MoreItem {
                    text: qsTranslate("Main", "Record sound only")
                    icon.source: "../icons/audio-lines.svg"
                    visible: controls.controller.recording.length === 0
                    onTriggered: controls.controller.startRecording(false)
                }
                MoreItem {
                    text: qsTranslate("Main", "Stop recording (%1)").arg(controls.clockTime(controls.controller.recordingTime))
                    icon.source: "../icons/square.svg"
                    visible: controls.controller.recording.length > 0
                    onTriggered: controls.controller.stopRecording()
                }
                MoreItem {
                    text: qsTranslate("Main", "Stats")
                    icon.source: "../icons/activity.svg"
                    checkable: true
                    checked: controls.statsShown
                    onTriggered: controls.statsRequested(checked)
                }
                MoreItem {
                    text: qsTranslate("Main", "Settings")
                    icon.source: "../icons/settings.svg"
                    onTriggered: controls.settingsRequested()
                }
                MenuSeparator {}
                MoreItem {
                    text: controls.updateInstalled
                          ? qsTranslate("Main", "Version %1 is ready").arg(controls.updateVersion) : qsTranslate("Main", "Check for updates")
                    icon.source: "../icons/refresh-cw.svg"
                    onTriggered: controls.updatesRequested()
                }
                MoreItem {
                    text: qsTranslate("Main", "Report a problem")
                    icon.source: "../icons/bug.svg"
                    onTriggered: controls.reportRequested(false)
                }
                MoreItem {
                    text: qsTranslate("Main", "Suggest a feature")
                    icon.source: "../icons/lightbulb.svg"
                    onTriggered: controls.reportRequested(true)
                }
                MoreItem {
                    text: qsTranslate("Main", "About ratcast")
                    icon.source: "../icons/info.svg"
                    onTriggered: controls.aboutRequested()
                }
            }
        }
        Button {
            Layout.leftMargin: controls.compact ? 0 : 8
            Layout.preferredHeight: 52
            topInset: 2
            bottomInset: 2
            text: qsTranslate("Main", "Leave")
            icon.source: "../icons/phone-off.svg"
            display: controls.compact ? AbstractButton.IconOnly : AbstractButton.TextBesideIcon
            Material.background: Material.color(Material.Red, Material.Shade700)
            Material.roundedScale: Material.FullScale
            onClicked: controls.controller.leave()
            ToolTip.visible: hovered && controls.compact
            ToolTip.text: text
        }
    }
}
