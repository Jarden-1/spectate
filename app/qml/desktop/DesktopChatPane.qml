import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Controls.impl
import QtQuick.Dialogs
import QtQuick.Layouts
import Ratcast.Call
import ".."

// What is said: the messages down a pane, the newest at the bottom, a box
// to write in under them (Enter sends, Shift+Enter breaks the line). A
// text shows as it was written, its web links opening in the browser.
Pane {
    id: chatPane

    required property CallController controller
    required property bool mobile
    required property bool windowActive
    required property var memberName
    signal imageRequested(var file)
    property bool shown: false

    padding: 0
    Material.elevation: 2

    // A phone's keyboard would cover what was said: written in when touched.
    onShownChanged: if (shown) {
        if (!chatPane.mobile)
            draft.forceActiveFocus()
        messages.following = true
        messages.positionViewAtEnd()
    }

    // Read while shown in a window in front.
    Binding {
        target: chatPane.controller.chat
        property: "reading"
        value: chatPane.visible && chatPane.windowActive
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 12
            Layout.topMargin: 8

            Label {
                Layout.fillWidth: true
                text: qsTranslate("Main", "Chat")
                font.pixelSize: 20
                font.bold: true
            }
            ToolButton {
                text: qsTranslate("Main", "Close")
                display: AbstractButton.IconOnly
                icon.source: "../icons/x.svg"
                onClicked: chatPane.shown = false
            }
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            Label {
                anchors.centerIn: parent
                text: qsTranslate("Main", "Nothing said yet")
                opacity: 0.5
                visible: messages.count === 0
            }

            ListView {
                id: messages

                // At the newest: a message coming is followed; scrolled
                // up to read, the view stays. Only the user's own scrolling
                // decides which — a flick, a drag, the wheel, the bar: the
                // view's own moves (its messages measured as they come,
                // their pictures loaded, positionViewAtEnd() on estimates)
                // pass through places short of the end, and would stop it.
                property bool following: true

                function atEnd() {
                    return originY + contentHeight + bottomMargin - contentY - height < 24
                }
                function follow() {
                    if (following && !moving && !messagesBar.pressed)
                        positionViewAtEnd()
                }

                anchors.fill: parent
                clip: true
                model: chatPane.controller.chat
                bottomMargin: 8
                onMovementEnded: following = atEnd()
                onContentYChanged: if (messagesBar.pressed) following = atEnd()
                onCountChanged: Qt.callLater(follow)
                onContentHeightChanged: Qt.callLater(follow)
                onHeightChanged: Qt.callLater(follow)
                ScrollBar.vertical: ScrollBar { id: messagesBar }

                delegate: MessageView {
                    required property string name
                    width: ListView.view.width
                    call: chatPane.controller
                    shownName: mine ? (chatPane.controller.name || qsTranslate("Main", "You"))
                                    : chatPane.memberName(name, peer)
                    onOpened: file => chatPane.imageRequested(file)
                }
            }
        }

        // The files to go with the next message: each with its picture or
        // a file's icon, its name and size, taken off by its cross; one
        // still being read through turning.
        Flow {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            Layout.rightMargin: 8
            Layout.topMargin: 6
            spacing: 6
            visible: chatPane.controller.draftFiles.length > 0

            Repeater {
                model: chatPane.controller.draftFiles

                Rectangle {
                    id: chip
                    required property var modelData
                    width: chipRow.implicitWidth + 12
                    height: 44
                    radius: 6
                    color: Qt.rgba(1, 1, 1, 0.07)

                    RowLayout {
                        id: chipRow
                        anchors.verticalCenter: parent.verticalCenter
                        x: 6
                        spacing: 6

                        Item {
                            Layout.preferredWidth: 32
                            Layout.preferredHeight: 32

                            Image {
                                anchors.fill: parent
                                source: chip.modelData.url
                                sourceSize: Qt.size(64, 64)
                                fillMode: Image.PreserveAspectCrop
                                asynchronous: true
                                visible: chip.modelData.image
                            }
                            IconImage {
                                anchors.centerIn: parent
                                source: "../icons/file.svg"
                                sourceSize: Qt.size(22, 22)
                                color: Material.foreground
                                opacity: 0.8
                                visible: chip.modelData.ready && !chip.modelData.image
                            }
                            BusyIndicator {
                                anchors.fill: parent
                                running: !chip.modelData.ready
                            }
                        }
                        ColumnLayout {
                            spacing: 0
                            Label {
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                Layout.maximumWidth: 150
                                text: chip.modelData.name
                                font.pixelSize: 13
                            }
                            Label {
                                text: chip.modelData.ready ? chip.modelData.size
                                                           : qsTranslate("Main", "Getting it ready…")
                                font.pixelSize: 11
                                opacity: 0.6
                            }
                        }
                        ToolButton {
                            Layout.preferredWidth: 32
                            Layout.preferredHeight: 32
                            padding: 4
                            display: AbstractButton.IconOnly
                            icon.source: "../icons/x.svg"
                            icon.width: 14
                            icon.height: 14
                            onClicked: chatPane.controller.removeDraftFile(chip.modelData.key)
                            ToolTip.visible: hovered
                            ToolTip.text: qsTranslate("Main", "Remove")
                        }
                    }
                }
            }
        }

        // The box, a clip to attach files by, and a button that sends it
        // as Enter does.
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 8
            spacing: 4

            ToolButton {
                Layout.alignment: Qt.AlignBottom
                text: qsTranslate("Main", "Attach files")
                display: AbstractButton.IconOnly
                icon.source: "../icons/paperclip.svg"
                onClicked: attachDialog.open()
                ToolTip.visible: hovered
                ToolTip.text: chatPane.mobile ? text : qsTranslate("Main", "Attach files (or drop them here, or paste)")
            }
            FileDialog {
                id: attachDialog
                title: qsTranslate("Main", "Attach files")
                fileMode: FileDialog.OpenFiles
                onAccepted: {
                    chatPane.controller.attachFiles(selectedFiles)
                    if (!chatPane.mobile)
                        draft.forceActiveFocus()
                }
            }

            ScrollView {
                Layout.fillWidth: true
                Layout.maximumHeight: 120

                TextArea {
                    id: draft
                    placeholderText: qsTranslate("Main", "Say something")
                    wrapMode: TextArea.Wrap

                    function send() {
                        // One's own message is seen sent, wherever one read.
                        if (chatPane.controller.say(text)) {
                            clear()
                            messages.following = true
                            Qt.callLater(messages.follow)
                        }
                    }
                    function sendOn(event) {
                        if (event.modifiers & Qt.ShiftModifier) {
                            event.accepted = false
                            return
                        }
                        send()
                    }
                    Keys.onReturnPressed: event => sendOn(event)
                    Keys.onEnterPressed: event => sendOn(event)
                    // A file or an image on the clipboard goes with the
                    // message; words are pasted as words.
                    Keys.onPressed: event => {
                        if (event.matches(StandardKey.Paste) && chatPane.controller.attachClipboard())
                            event.accepted = true
                    }
                }
            }
            ToolButton {
                readonly property bool ready: (draft.text.trim().length > 0
                                               || chatPane.controller.draftFiles.length > 0) && chatPane.controller.draftReady
                Layout.alignment: Qt.AlignBottom
                text: qsTranslate("Main", "Send")
                display: AbstractButton.IconOnly
                icon.source: "../icons/send.svg"
                icon.color: ready ? Material.accent : Material.hintTextColor
                enabled: ready
                onClicked: draft.send()
                ToolTip.visible: hovered
                ToolTip.text: qsTranslate("Main", "Send (Enter)")
            }
        }
    }
}
