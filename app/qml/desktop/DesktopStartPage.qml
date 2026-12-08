import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Ratcast.Update
import ".."

// Scrolled where the window is too low for it all (a phone on its side);
// in the middle of what the friends leave where it is not.
Flickable {
    id: startScroll
    required property string profileName
    required property string profileTag
    required property string roomNotice
    required property var recentRooms
    required property string ratcastVersion
    required property string libratsVersion
    required property bool animateLogo
    required property Updater updateSource
    readonly property alias roomCodeOpen: startColumn.linkOpen

    signal nameEdited(string name)
    signal roomCodeRequested(string code)
    signal recentRoomRequested(string link)
    signal forgetRoomRequested(string link)
    signal aboutRequested()

    function dismissRoomCode() { startColumn.linkOpen = false }
    contentHeight: Math.max(height, startColumn.implicitHeight + 32)
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}
    // Back from a room, the start as it first is.
    onVisibleChanged: if (!visible) startColumn.linkOpen = false

    /// Who was in a room left, as recentRooms keeps them: three names at most.
    function recentNames(names) {
        if (names.length === 0)
            return qsTranslate("Main", "Someone without a name")
        const shown = names.slice(0, 3).join(", ")
        return names.length > 3 ? qsTranslate("Main", "%1 and %2 more").arg(shown).arg(names.length - 3) : shown
    }

    /// When a room was left: today's and yesterday's by the time alone.
    function leftWhen(left) {
        const day = date => new Date(date.getFullYear(), date.getMonth(), date.getDate()).getTime()
        const days = Math.round((day(new Date()) - day(left)) / 86400000)
        const time = left.toLocaleTimeString(Qt.locale(), Locale.ShortFormat)
        if (days === 0)
            return qsTranslate("Main", "left today at %1").arg(time)
        if (days === 1)
            return qsTranslate("Main", "left yesterday at %1").arg(time)
        return qsTranslate("Main", "left %1").arg(left.toLocaleString(Qt.locale(), Locale.ShortFormat))
    }

    /// A rounded backing on the start, its content one column inside.
    component StartCard: Rectangle {
        default property alias content: cardColumn.data
        property alias spacing: cardColumn.spacing
        property real padding: 16

        Layout.fillWidth: true
        implicitHeight: cardColumn.implicitHeight + 2 * padding
        radius: 12
        color: Qt.rgba(Material.foreground.r, Material.foreground.g, Material.foreground.b, 0.05)

        ColumnLayout {
            id: cardColumn
            anchors.fill: parent
            anchors.margins: parent.padding
            spacing: 8
        }
    }

    ColumnLayout {
        id: startColumn
        /// The field for a room's link shown, under the two ways in.
        property bool linkOpen: false
        /// The name being changed: its field in place of it.
        property bool nameOpen: false
        /// Its field shown: while it changes, while it has the focus, and
        /// while there is no name.
        readonly property bool nameShown: nameOpen || nameField.activeFocus
                                          || startScroll.profileName.length === 0

        x: (startScroll.width - width) / 2
        y: Math.max(16, (startScroll.height - implicitHeight) / 2)
        width: Math.min(startScroll.width - 32, 420)
        spacing: 16

        // As large as the rest leaves room for; none where that is less
        // than its least (a phone on its side).
        RatLogo {
            /// The height the rest leaves it: the title over it a little.
            readonly property real room: startScroll.height - 32 - startTitle.implicitHeight
                                         - startRest.implicitHeight - 2 * startColumn.spacing + 8

            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: Math.min(startColumn.width, 440,
                                            room * implicitWidth / implicitHeight)
            Layout.preferredHeight: Layout.preferredWidth * implicitHeight / implicitWidth
            visible: room >= 140 * implicitHeight / implicitWidth
            running: visible && startScroll.visible && startScroll.animateLogo
        }

        // The name and which ratcast this is, the About dialog a click away.
        ColumnLayout {
            id: startTitle
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: -8
            spacing: 0

            Label {
                Layout.alignment: Qt.AlignHCenter
                text: "Bazaar Spectate"
                font.pixelSize: 32
                font.bold: true
            }
            Label {
                Layout.alignment: Qt.AlignHCenter
                text: "v" + startScroll.ratcastVersion + "  ·  librats " + startScroll.libratsVersion
                font.pixelSize: 12
                opacity: versionHover.hovered ? 0.9 : 0.5

                HoverHandler {
                    id: versionHover
                    cursorShape: Qt.PointingHandCursor
                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                }
                TapHandler {
                    onTapped: startScroll.aboutRequested()
                }
                ToolTip.visible: versionHover.hovered
                ToolTip.text: qsTranslate("Main", "About ratcast")
                ToolTip.delay: 300
            }
        }

        ColumnLayout {
            id: startRest
            Layout.fillWidth: true
            spacing: 16

            // A new version on its way or in place, only while there is
            // one: checking and updating by itself are the About dialog's.
            StartCard {
                visible: startUpdate.news

                UpdatePanel {
                    id: startUpdate
                    Layout.fillWidth: true
                    updater: startScroll.updateSource
                    controls: false
                }
            }

            // Who this is, and the two ways into a room.
            StartCard {
                spacing: 12

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    visible: !startColumn.nameShown

                    Avatar {
                        name: startScroll.profileName
                        tag: startScroll.profileTag
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0

                        Label {
                            Layout.fillWidth: true
                            text: startScroll.profileName
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            font.pixelSize: 16
                        }
                        Label {
                            Layout.fillWidth: true
                            text: qsTranslate("Main", "Your name, as the others see it")
                            elide: Text.ElideRight
                            font.pixelSize: 11
                            opacity: 0.6
                        }
                    }
                    ToolButton {
                        display: AbstractButton.IconOnly
                        icon.source: "../icons/pencil.svg"
                        onClicked: {
                            startColumn.nameOpen = true
                            nameField.forceActiveFocus()
                            nameField.selectAll()
                        }
                        ToolTip.visible: hovered
                        ToolTip.text: qsTranslate("Main", "Change your name")
                        ToolTip.delay: 300
                    }
                }
                // In its place while it changes, and while there is none.
                RowLayout {
                    Layout.fillWidth: true
                    visible: startColumn.nameShown

                    TextField {
                        id: nameField
                        Layout.fillWidth: true
                        placeholderText: qsTranslate("Main", "Your name, as the others see it")
                        text: startScroll.profileName
                        maximumLength: 32
                        onTextEdited: startScroll.nameEdited(text)
                        onEditingFinished: startColumn.nameOpen = false
                        Keys.onEscapePressed: startColumn.forceActiveFocus()
                    }
                    ToolButton {
                        display: AbstractButton.IconOnly
                        icon.source: "../icons/check.svg"
                        highlighted: true
                        visible: startScroll.profileName.length > 0
                        onClicked: startColumn.forceActiveFocus()
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 1
                    color: Material.foreground
                    opacity: 0.08
                }

                // Side by side where both fit whole; narrower, one under another.
                GridLayout {
                    Layout.fillWidth: true
                    columns: width >= 2 * Math.max(makeRoom.implicitWidth, joinByLink.implicitWidth)
                             + columnSpacing ? 2 : 1
                    columnSpacing: 8
                    rowSpacing: 0

                    Button {
                        id: makeRoom
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1  // columns alike
                        text: qsTranslate("Main", "Make a room")
                        icon.source: "../icons/plus.svg"
                        highlighted: true
                        onClicked: startScroll.roomCodeRequested("")
                    }
                    Button {
                        id: joinByLink
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        text: qsTranslate("Main", "Join by room code")
                        icon.source: "../icons/log-in.svg"
                        checkable: true
                        checked: startColumn.linkOpen
                        onClicked: {
                            startColumn.linkOpen = !startColumn.linkOpen
                            if (startColumn.linkOpen)
                                linkField.forceActiveFocus()
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    visible: startColumn.linkOpen

                    TextField {
                        id: linkField
                        Layout.fillWidth: true
                        placeholderText: qsTranslate("Main", "Room code")
                        onAccepted: if (text.trim().length > 0) startScroll.roomCodeRequested(text.trim())
                        Keys.onEscapePressed: startColumn.linkOpen = false
                    }
                    ToolButton {
                        display: AbstractButton.IconOnly
                        icon.source: "../icons/log-in.svg"
                        highlighted: true
                        enabled: linkField.text.trim().length > 0
                        onClicked: startScroll.roomCodeRequested(linkField.text.trim())
                        ToolTip.visible: hovered
                        ToolTip.text: qsTranslate("Main", "Join")
                        ToolTip.delay: 300
                    }
                    ToolButton {
                        display: AbstractButton.IconOnly
                        icon.source: "../icons/x.svg"
                        onClicked: startColumn.linkOpen = false
                        ToolTip.visible: hovered
                        ToolTip.text: qsTranslate("Main", "Cancel")
                        ToolTip.delay: 300
                    }
                }

                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: startScroll.roomNotice
                    color: Material.color(Material.Orange)
                    visible: text.length > 0
                }
            }

            // The rooms last left, a way back without their link: whoever
            // is still there is met again.
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 6
                visible: startScroll.recentRooms.length > 0

                Label {
                    Layout.leftMargin: 4
                    text: qsTranslate("Main", "Recent rooms")
                    font.pixelSize: 12
                    opacity: 0.6
                }
                StartCard {
                    padding: 4
                    spacing: 0

                    Repeater {
                        model: startScroll.recentRooms

                        ItemDelegate {
                            id: recent
                            required property var modelData
                            Layout.fillWidth: true
                            leftPadding: 12
                            rightPadding: 4
                            topPadding: 4
                            bottomPadding: 4
                            onClicked: startScroll.recentRoomRequested(modelData.link)

                            contentItem: RowLayout {
                                spacing: 12

                                DesktopGlyph {
                                    glyph: "history"
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 0

                                    Label {
                                        Layout.fillWidth: true
                                        text: startScroll.recentNames(recent.modelData.names)
                                        textFormat: Text.PlainText
                                        elide: Text.ElideRight
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        text: startScroll.leftWhen(recent.modelData.left)
                                        elide: Text.ElideRight
                                        font.pixelSize: 11
                                        opacity: 0.6
                                    }
                                }
                                ToolButton {
                                    display: AbstractButton.IconOnly
                                    icon.source: "../icons/log-in.svg"
                                    highlighted: true
                                    onClicked: startScroll.recentRoomRequested(recent.modelData.link)
                                    ToolTip.visible: hovered
                                    ToolTip.text: qsTranslate("Main", "Join")
                                }
                                ToolButton {
                                    display: AbstractButton.IconOnly
                                    icon.source: "../icons/x.svg"
                                    onClicked: startScroll.forgetRoomRequested(recent.modelData.link)
                                    ToolTip.visible: hovered
                                    ToolTip.text: qsTranslate("Main", "Forget")
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
