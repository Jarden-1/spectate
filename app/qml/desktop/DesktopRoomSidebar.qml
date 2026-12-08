import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Ratcast.Call
import ".."

// Who is in it, and how to bring others; narrow, under the stage, the
// first invite only until the others are asked for.
Pane {
    id: side
    required property CallController controller
    required property PeopleController contacts
    required property real windowWidth
    required property string roomCode
    required property string roomError
    required property string groupTitle
    required property var memberName

    Material.elevation: 2

    component Badge: Label {
        font.pixelSize: 11
        opacity: 0.7
    }

    // Scrolled as one when it does not fit (a phone on its side, a share
    // above it): the members always within reach.
    Flickable {
        id: sideScroll
        anchors.fill: parent
        contentHeight: sideColumn.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}

        ColumnLayout {
            id: sideColumn
            width: sideScroll.width
            spacing: 8

            DesktopPlainLabel {
                Layout.fillWidth: true
                text: side.controller.group.length > 0 ? side.groupTitle : qsTranslate("Main", "Room")
                font.pixelSize: 20
                font.bold: true
            }
            Label {
                Layout.fillWidth: true
                text: side.controller.group.length > 0 ? qsTranslate("Main", "Send the group's link to whoever is to join:")
                                            : qsTranslate("Main", "Send the link to whoever is to join:")
                wrapMode: Text.Wrap
                opacity: 0.7
                font.pixelSize: 12
            }

            // The one link that works anywhere, the first invite; the others,
            // this device's addresses, a menu away.
            Rectangle {
                id: invite

                readonly property string link: side.controller.invites.length > 0 ? side.controller.invites[0] : ""
                property bool copied: false

                Layout.fillWidth: true
                implicitHeight: inviteColumn.implicitHeight + 16
                radius: 8
                color: Qt.rgba(Material.foreground.r, Material.foreground.g, Material.foreground.b,
                               0.06)

                Timer {
                    id: copiedShown
                    interval: 1500
                    onTriggered: invite.copied = false
                }

                ColumnLayout {
                    id: inviteColumn
                    anchors.fill: parent
                    anchors.margins: 8
                    anchors.leftMargin: 12
                    anchors.topMargin: 2
                    spacing: 0

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 0

                        Label {
                            Layout.fillWidth: true
                            text: side.roomCode || invite.link.replace(/^https:\/\//, "")
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            font.pixelSize: 12
                            opacity: 0.8
                        }
                        ToolButton {
                            display: AbstractButton.IconOnly
                            icon.source: "../icons/qr-code.svg"
                            onClicked: inviteQr.open()
                            ToolTip.visible: hovered
                            ToolTip.text: qsTranslate("Main", "Show it as a QR code")
                        }
                        ToolButton {
                            display: AbstractButton.IconOnly
                            icon.source: "../icons/ellipsis.svg"
                            visible: side.controller.invites.length > 1
                            onClicked: otherInvites.open()
                            ToolTip.visible: hovered
                            ToolTip.text: qsTranslate("Main", "Links for the same network")
                        }
                    }
                    Button {
                        Layout.fillWidth: true
                        text: invite.copied ? qsTranslate("Main", "Copied") : qsTranslate("Main", "Copy invitation")
                        icon.source: invite.copied ? "../icons/check.svg" : "../icons/copy.svg"
                        highlighted: true
                        onClicked: {
                            side.controller.copy(side.roomCode || invite.link)
                            invite.copied = true
                            copiedShown.restart()
                        }
                    }
                }
            }

            Popup {
                id: inviteQr

                parent: Overlay.overlay
                anchors.centerIn: parent
                modal: true
                padding: 16

                ColumnLayout {
                    spacing: 8

                    QrCode {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.preferredWidth: 240
                        Layout.preferredHeight: 240
                        text: invite.link
                    }
                    Label {
                        Layout.maximumWidth: 240
                        text: qsTranslate("Main", "Point a phone's camera at it to join the room there.")
                        wrapMode: Text.Wrap
                        horizontalAlignment: Text.AlignHCenter
                        opacity: 0.7
                    }
                }
            }

            // This device's addresses: straight to it, for someone on the
            // same network — no internet needed, nor a server.
            Dialog {
                id: otherInvites

                parent: Overlay.overlay
                anchors.centerIn: parent
                width: Math.min(side.windowWidth - 32, 480)
                modal: true
                title: qsTranslate("Main", "Links for the same network")
                standardButtons: Dialog.Close

                ColumnLayout {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    spacing: 8

                    Label {
                        Layout.fillWidth: true
                        text: qsTranslate("Main", "These lead straight to this device, by its address on each network it is on: for someone on the same Wi-Fi or network, even with no internet. Anywhere else, send the main link.")
                        wrapMode: Text.Wrap
                        opacity: 0.7
                    }
                    Repeater {
                        model: side.controller.invites.slice(1)

                        RowLayout {
                            required property string modelData
                            Layout.fillWidth: true

                            TextField {
                                Layout.fillWidth: true
                                readOnly: true
                                text: modelData
                                selectByMouse: true
                                font.pixelSize: 12
                            }
                            ToolButton {
                                display: AbstractButton.IconOnly
                                icon.source: "../icons/copy.svg"
                                onClicked: side.controller.copy(modelData)
                                ToolTip.visible: hovered
                                ToolTip.text: qsTranslate("Main", "Copy invitation")
                            }
                        }
                    }
                }
            }

            Label {
                Layout.topMargin: 8
                text: qsTranslate("Main", "In the room")
                font.bold: true
            }

            // This side first.
            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Avatar {
                    Layout.margins: 6
                    name: side.controller.name
                    tag: side.contacts.tag
                    speaking: side.controller.speaking && !side.controller.muted && !side.controller.deafened
                }
                DesktopPlainLabel {
                    Layout.fillWidth: true
                    text: qsTranslate("Main", "%1 (you)").arg(side.memberName(side.controller.name, ""))
                }
                DesktopGlyph {
                    glyph: "screen-share"
                    visible: side.controller.sharing
                }
                DesktopGlyph {
                    glyph: side.controller.deafened ? "headphone-off" : "mic-off"
                    visible: side.controller.deafened || side.controller.muted
                }
            }

            ListView {
                Layout.fillWidth: true
                Layout.preferredHeight: contentHeight
                interactive: false
                model: side.controller.members

                delegate: Item {
                    id: member
                    required property string peerId
                    required property string peer
                    required property string name
                    required property bool muted
                    required property bool deafened
                    required property bool speaking
                    required property bool sharing
                    required property bool reconnecting
                    required property real volume
                    required property bool mutedHere
                    required property string person
                    required property string tag
                    required property bool isFriend
                    required property bool befriendable
                    width: ListView.view.width
                    height: memberRow.implicitHeight

                    // A click anywhere along it: how loud they are heard here.
                    Rectangle {
                        anchors.fill: parent
                        radius: 6
                        color: Material.foreground
                        opacity: memberHover.hovered ? 0.07 : 0
                        Behavior on opacity {
                            NumberAnimation {
                                duration: 100
                            }
                        }
                    }
                    HoverHandler {
                        id: memberHover
                        cursorShape: Qt.PointingHandCursor
                        // A touch hovers nothing: no tip or highlight left behind.
                        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                    }
                    TapHandler {
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        onTapped: hearing.open()
                    }

                    RowLayout {
                        id: memberRow
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.rightMargin: 4
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 8

                        Avatar {
                            Layout.margins: 6
                            name: member.name
                            // One with no card yet still a colour of their own.
                            tag: member.tag.length > 0 ? member.tag : member.peer
                            speaking: member.speaking
                            reconnecting: member.reconnecting
                        }
                        DesktopPlainLabel {
                            Layout.fillWidth: true
                            text: side.memberName(member.name, member.peer)
                            opacity: member.speaking ? 1 : 0.85
                        }
                        // Whose: four characters that tell two of a name apart.
                        Badge {
                            text: member.tag
                            opacity: 0.45
                            visible: text.length > 0
                        }
                        DesktopGlyph {
                            glyph: "user"
                            visible: member.isFriend
                        }
                        Badge {
                            text: member.mutedHere ? qsTranslate("Main", "off for you")
                                                   : member.volume !== 1
                                                     ? qsTranslate("Main", "%1%").arg(Math.round(member.volume * 100))
                                                     : ""
                        }
                        Badge {
                            text: member.reconnecting ? qsTranslate("Main", "reconnecting…") : ""
                            color: Material.color(Material.Orange)
                        }
                        DesktopGlyph {
                            glyph: member.deafened ? "headphone-off" : "mic-off"
                            visible: !member.reconnecting && (member.deafened || member.muted)
                        }
                        Button {
                            visible: member.sharing
                            flat: true
                            font.pixelSize: 11
                            icon.source: side.controller.watching === member.peerId ? "../icons/eye.svg"
                                                                         : "../icons/tv-minimal-play.svg"
                            icon.width: 16
                            icon.height: 16
                            text: side.controller.watching === member.peerId ? qsTranslate("Main", "Watching") : qsTranslate("Main", "Watch")
                            enabled: side.controller.watching !== member.peerId
                            onClicked: side.controller.watch(member.peerId)
                        }
                    }

                    Popup {
                        id: hearing
                        y: member.height
                        width: member.width
                        padding: 12
                        background: Rectangle {
                            color: "#111214"
                            radius: 6
                            border.color: "#4e5058"
                        }

                        ColumnLayout {
                            anchors.fill: parent
                            spacing: 4

                            DesktopPlainLabel {
                                Layout.fillWidth: true
                                text: qsTranslate("Main", "%1, for you").arg(side.memberName(member.name, member.peer))
                                font.bold: true
                            }
                            // Whose the member is, and being friends.
                            RowLayout {
                                Layout.fillWidth: true
                                visible: member.person.length > 0

                                Label {
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 12
                                    opacity: 0.7
                                    text: member.person === side.contacts.person
                                          ? qsTranslate("Main", "You, on another device")
                                          : member.isFriend ? qsTranslate("Main", "Your friend")
                                          : member.befriendable ? ""
                                          : qsTranslate("Main", "Asked to be your friend")
                                    visible: text.length > 0
                                }
                                Button {
                                    text: qsTranslate("Main", "Add friend")
                                    icon.source: "../icons/user-plus.svg"
                                    flat: true
                                    visible: member.befriendable
                                    onClicked: side.controller.addFriend(member.peerId)
                                }
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                enabled: !member.mutedHere

                                Slider {
                                    id: volume
                                    Layout.fillWidth: true
                                    from: 0
                                    to: side.controller.maxVolume
                                    stepSize: 0.05
                                    value: member.volume
                                    onMoved: side.controller.setVolume(member.peerId, value)
                                }
                                Label {
                                    Layout.preferredWidth: 40
                                    horizontalAlignment: Text.AlignRight
                                    text: qsTranslate("Main", "%1%").arg(Math.round(volume.value * 100))
                                }
                            }
                            RowLayout {
                                CheckBox {
                                    text: qsTranslate("Main", "Mute for me")
                                    checked: member.mutedHere
                                    onToggled: side.controller.setMutedHere(member.peerId, checked)
                                }
                                Item {
                                    Layout.fillWidth: true
                                }
                                Button {
                                    text: qsTranslate("Main", "Reset")
                                    icon.source: "../icons/rotate-ccw.svg"
                                    flat: true
                                    visible: member.volume !== 1
                                    onClicked: {
                                        side.controller.setVolume(member.peerId, 1)
                                        volume.value = 1
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // A friend rung to this room, until they answer.
            RowLayout {
                Layout.fillWidth: true
                visible: side.contacts.ringing.name !== undefined
                spacing: 8

                Label {
                    Layout.fillWidth: true
                    text: qsTranslate("Main", "Calling %1…").arg(side.contacts.ringing.name ? side.contacts.ringing.name : qsTranslate("Main", "Someone"))
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                }
                ToolButton {
                    display: AbstractButton.IconOnly
                    icon.source: "../icons/phone-off.svg"
                    onClicked: side.contacts.hangUp()
                    ToolTip.visible: hovered
                    ToolTip.text: qsTranslate("Main", "Stop calling")
                }
            }

            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: side.roomError || side.controller.notice
                color: Material.color(Material.Orange)
                visible: text.length > 0
            }
        }
    }
}
