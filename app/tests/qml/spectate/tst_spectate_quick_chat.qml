import QtQuick
import QtTest
import "../../../qml/spectate/chat" as Chat

Item {
    ListModel {
        id: chatFeed
        property string requestedKey: ""
        signal messageAdded(string name, string text, string key, bool mine)
        function rowForKey(key) {
            requestedKey = key
            return -1
        }
    }
    ListModel { id: roomEvents }

    Component {
        id: chatWindowComponent
        Chat.SpectateChatWindow {
            width: 460
            height: 400
            chat: chatFeed
            eventLog: roomEvents
            draftText: ""
            jump: "message-1"
            draftError: ""
            canSend: false
            motionEnabled: false
            visible: true
        }
    }

    Component {
        id: quickChatComponent
        Chat.SpectateQuickChat {
            chat: chatFeed
            localName: "房主"
            draftText: ""
            draftError: ""
            canSend: draftText.trim().length > 0
            joined: true
            pointerInside: true
            motionEnabled: false
            gameWidth: 800
            placementArea: Qt.size(800, 500)
            savedPosition: Qt.point(0, 1)
            fontFamily: ""
            gameField: "#342515"
            gameGold: "#e6b165"
            gameHover: "#4a3020"
            gameInk: "#211a13"
            gameEdge: "#755132"
            visible: true
            onEditDraft: text => draftText = text
        }
    }

    SignalSpy { id: message; signalName: "messageRequested" }
    SignalSpy { id: sent; signalName: "sendRequested" }
    SignalSpy { id: closed; signalName: "closeRequested" }

    TestCase {
        name: "SpectateQuickChat"
        when: windowShown
        property var quickChat

        function init() {
            quickChat = createTemporaryObject(quickChatComponent, null)
            verify(quickChat)
            message.target = quickChat
            sent.target = quickChat
            message.clear()
            sent.clear()
        }

        function test_previewRoutesToOriginalMessageAndResets() {
            quickChat.joined = false
            chatFeed.messageAdded("访客", "离房后忽略", "old", false)
            verify(!quickChat.showingMessage)

            quickChat.joined = true
            chatFeed.messageAdded("访客", "  一条\n  消息  ", "message-1", false)
            tryVerify(() => quickChat.showingMessage)
            const previews = findChild(quickChat, "spectateQuickChatPreviews")
            verify(previews)
            tryVerify(() => previews.itemAt(0) !== null)
            const preview = previews.itemAt(0)
            compare(preview.previewText, "一条 消息")
            preview.clicked()
            compare(message.count, 1)
            compare(message.signalArguments[0][0], "message-1")

            quickChat.reset()
            verify(!quickChat.showingMessage)
            verify(!quickChat.expanded)
        }

        function test_fullChatLooksUpMessageAndReportsNativeClose() {
            const chatWindow = createTemporaryObject(chatWindowComponent, null)
            verify(chatWindow)
            closed.target = chatWindow
            closed.clear()
            chatFeed.requestedKey = ""
            chatWindow.showMessage()
            compare(chatFeed.requestedKey, "message-1")
            chatWindow.close()
            compare(closed.count, 1)
        }

        function test_editSendAndCollapseKeepsDraft() {
            const toggle = findChild(quickChat, "spectateQuickChatToggle")
            const draft = findChild(quickChat, "spectateQuickChatDraft")
            verify(toggle)
            verify(draft)
            toggle.clicked()
            verify(quickChat.expanded)
            draft.text = "hello"
            draft.textEdited()
            compare(quickChat.draftText, "hello")
            draft.accepted()
            compare(sent.count, 1)

            quickChat.pointerInside = false
            tryVerify(() => !quickChat.expanded)
            compare(quickChat.draftText, "hello")
        }
    }
}
