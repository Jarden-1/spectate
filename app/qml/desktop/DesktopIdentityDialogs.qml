import QtQuick
import QtQuick.Controls
import Ratcast.Call

Item {
    id: dialogs

    required property PeopleController contacts
    required property CallController controller
    required property Item dialogOverlay
    required property real windowWidth

    signal attentionRequested()

    // Another device opened this person's device link: it may become them.
    Dialog {
        title: qsTranslate("Main", "A device asks to become you")
        modal: true
        anchors.centerIn: dialogs.dialogOverlay
        width: Math.min(dialogs.windowWidth - 48, 420)
        visible: dialogs.contacts.deviceAsking.length > 0
        closePolicy: Popup.NoAutoClose

        Label {
            width: parent.width
            text: qsTranslate("Main", "“%1” opened your device link. Allowed, it gets your key and your friends, and is you from then on.")
                      .arg(dialogs.contacts.deviceAsking)
            wrapMode: Text.Wrap
        }
        footer: DialogButtonBox {
            Button {
                text: qsTranslate("Main", "Allow")
                icon.source: "../icons/check.svg"
                highlighted: true
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            }
            Button {
                text: qsTranslate("Main", "Refuse")
                flat: true
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            }
        }
        onAccepted: dialogs.contacts.allowDevice(true)
        onRejected: dialogs.contacts.allowDevice(false)
    }

    // A friend rings: answered, their room joined (this one left); the first
    // of several, the others after.
    Dialog {
        id: ringDialog

        readonly property var ring: dialogs.contacts.rings.length > 0 ? dialogs.contacts.rings[0] : null

        title: qsTranslate("Main", "%1 is calling").arg(ring && ring.name.length > 0 ? ring.name : qsTranslate("Main", "Someone"))
        modal: true
        anchors.centerIn: dialogs.dialogOverlay
        width: Math.min(dialogs.windowWidth - 48, 420)
        visible: ring !== null
        closePolicy: Popup.NoAutoClose
        onVisibleChanged: if (visible) dialogs.attentionRequested()

        Label {
            width: parent.width
            // To a group's room: a member of the group from then on.
            text: ringDialog.ring === null ? ""
                : ringDialog.ring.group.length > 0
                    ? (dialogs.controller.state === CallController.Idle
                        ? qsTranslate("Main", "Answer to join the group %1 and its room.")
                        : qsTranslate("Main", "Answer to leave this room and join the group %1 in its room."))
                          .arg(ringDialog.ring.group)
                : dialogs.controller.state === CallController.Idle
                    ? qsTranslate("Main", "Answer to join their room.")
                    : qsTranslate("Main", "Answer to leave this room and join theirs.")
            wrapMode: Text.Wrap
        }
        footer: DialogButtonBox {
            Button {
                text: qsTranslate("Main", "Answer")
                icon.source: "../icons/phone.svg"
                highlighted: true
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            }
            Button {
                text: qsTranslate("Main", "Decline")
                icon.source: "../icons/phone-off.svg"
                flat: true
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            }
        }
        onAccepted: if (ring) dialogs.controller.acceptRing(ring.id)
        onRejected: if (ring) dialogs.contacts.answerRing(ring.id, false)
    }
}
