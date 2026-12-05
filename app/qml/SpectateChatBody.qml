import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: chatBody
    required property var chat
    required property var eventLog
    required property string draft
    required property string jump
    required property string error
    required property Component sendButton
    signal editDraft(string message)
    signal send()
    spacing: 8
    function focusMessage() { message.forceActiveFocus() }
    function showMessage() {
        const target = chatBody.jump ? chatBody.chat.rowForKey(chatBody.jump) : -1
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
        model: chatBody.chat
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
                    color: chatRow.messageKey === chatBody.jump ? "#765130" : chatRow.mine ? "#604125" : "#3b2a21"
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
        visible: chatBody.eventLog.count > 0
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(contentHeight, 40)
        clip: true
        model: chatBody.eventLog
        onCountChanged: Qt.callLater(positionViewAtEnd)
        delegate: Label {
            required property string line
            text: line
            textFormat: Text.PlainText
            color: "#c9a881"
        }
    }
    Label {
        visible: !!chatBody.error || chatBody.draft.length >= 450
        text: chatBody.error || chatBody.draft.length + " / 500 字"
        color: chatBody.error || chatBody.draft.length > 500 ? "#ffc098" : "#ddbd95"
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        TextField {
            id: message
            Layout.fillWidth: true
            text: chatBody.draft
            placeholderText: "输入房间消息"
            Accessible.name: "房间消息"
            onTextEdited: chatBody.editDraft(text)
            onAccepted: chatBody.send()
        }
        Loader { sourceComponent: chatBody.sendButton }
    }
}
