import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Ratcast.Call

Item {
    id: notices
    required property Item overlay
    required property real windowWidth
    required property bool mobile
    required property PeopleController contacts
    required property CallController controller
    signal joinGroupRequested(string group)
    signal alertRequested(string text)

    // Someone sharing in a group's room this device is not in: told for a
    // while at the top, the window's icon flashing, and from the tray when
    // the window is in it; joined from here when in no room.
    Popup {
        id: shareNotice

        property string group
        property string text

        parent: notices.overlay
        x: (parent.width - width) / 2
        y: 12
        width: Math.min(notices.windowWidth - 32, 420)
        padding: 12
        closePolicy: Popup.CloseOnEscape

        Timer {
            id: shareNoticeFor
            interval: 15000
            onTriggered: shareNotice.close()
        }

        RowLayout {
            width: parent.width
            spacing: 8

            DesktopGlyph {
                glyph: "screen-share"
                color: Material.accent
            }
            Label {
                Layout.fillWidth: true
                text: shareNotice.text
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
            }
            Button {
                text: qsTranslate("Main", "Join")
                icon.source: "../icons/log-in.svg"
                highlighted: true
                visible: notices.controller.state === CallController.Idle
                onClicked: {
                    shareNotice.close()
                    notices.joinGroupRequested(shareNotice.group)
                }
            }
            ToolButton {
                display: AbstractButton.IconOnly
                icon.source: "../icons/x.svg"
                onClicked: shareNotice.close()
            }
        }
    }

    // A recording kept: where, told at the top for a while, its folder
    // opened from here.
    Popup {
        id: recordedNotice

        parent: notices.overlay
        x: (parent.width - width) / 2
        y: 12 + (shareNotice.visible ? shareNotice.height + 8 : 0)
           + (friendNotice.visible ? friendNotice.height + 8 : 0)
        width: Math.min(notices.windowWidth - 32, 420)
        padding: 12
        closePolicy: Popup.CloseOnEscape

        Timer {
            id: recordedNoticeFor
            interval: 10000
            onTriggered: recordedNotice.close()
        }
        Connections {
            target: notices.controller
            function onRecordedChanged() {
                recordedNotice.open()
                recordedNoticeFor.restart()
            }
        }

        RowLayout {
            width: parent.width
            spacing: 8

            DesktopGlyph {
                glyph: "save"
                color: Material.accent
            }
            Label {
                Layout.fillWidth: true
                text: qsTranslate("Main", "The recording is saved: %1").arg(notices.controller.recorded.split(/[\\/]/).pop())
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
            }
            Button {
                text: qsTranslate("Main", "Show")
                icon.source: "../icons/folder-open.svg"
                visible: !notices.mobile
                onClicked: {
                    recordedNotice.close()
                    notices.controller.showRecorded()
                }
            }
            ToolButton {
                display: AbstractButton.IconOnly
                icon.source: "../icons/x.svg"
                onClicked: recordedNotice.close()
            }
        }
    }

    // What came of being friends, told at the top over anything, a room or
    // full screen; one who asks answered from here too.
    Popup {
        id: friendNotice

        /// Who asks, their key in hex; "" when only told.
        property string asking
        property string text

        parent: notices.overlay
        x: (parent.width - width) / 2
        y: 12 + (shareNotice.visible ? shareNotice.height + 8 : 0)
        width: Math.min(notices.windowWidth - 32, 420)
        padding: 12
        closePolicy: Popup.CloseOnEscape

        Timer {
            id: friendNoticeFor
            interval: friendNotice.asking.length > 0 ? 20000 : 6000
            onTriggered: friendNotice.close()
        }

        RowLayout {
            width: parent.width
            spacing: 8

            DesktopGlyph {
                glyph: "user-plus"
                color: Material.accent
            }
            Label {
                Layout.fillWidth: true
                text: friendNotice.text
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
            }
            ToolButton {
                display: AbstractButton.IconOnly
                icon.source: "../icons/check.svg"
                icon.color: Material.color(Material.Green)
                visible: friendNotice.asking.length > 0
                onClicked: {
                    notices.contacts.accept(friendNotice.asking)
                    friendNotice.close()
                }
                ToolTip.visible: hovered
                ToolTip.text: qsTranslate("Main", "Accept")
            }
            // One who asks: declined. Only told: closed. An answer put off
            // is the timer's or Escape's, the request still in the list.
            ToolButton {
                display: AbstractButton.IconOnly
                icon.source: "../icons/x.svg"
                onClicked: {
                    if (friendNotice.asking.length > 0)
                        notices.contacts.decline(friendNotice.asking)
                    friendNotice.close()
                }
                ToolTip.visible: hovered && friendNotice.asking.length > 0
                ToolTip.text: qsTranslate("Main", "Decline")
            }
        }
    }

    Connections {
        target: notices.contacts
        function onFriendNews(notice, asking) {
            friendNotice.asking = asking
            friendNotice.text = notice
            friendNotice.open()
            friendNoticeFor.restart()
            notices.alertRequested(notice)
        }
        function onShares(group, groupName, name) {
            shareNotice.group = group
            shareNotice.text = qsTranslate("Main", "%1 is sharing in %2")
                .arg(name.length > 0 ? name : qsTranslate("Main", "Someone"))
                .arg(groupName.length > 0 ? groupName : qsTranslate("Main", "a group"))
            shareNotice.open()
            shareNoticeFor.restart()
            notices.alertRequested(shareNotice.text)
        }
    }
}
