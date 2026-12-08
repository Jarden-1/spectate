import QtQml.Models
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Controls.impl
import QtQuick.Layouts
import "../controls"

Window {
    id: quickChat
    objectName: "spectateQuickChat"
    required property var chat
    required property string localName
    required property string draftText
    required property string draftError
    required property bool canSend
    required property bool joined
    required property bool pointerInside
    required property bool motionEnabled
    required property int gameWidth
    required property size placementArea
    required property point savedPosition
    required property string fontFamily
    required property color gameField
    required property color gameGold
    required property color gameHover
    required property color gameInk
    required property color gameEdge
    signal editDraft(string text)
    signal sendRequested()
    signal messageRequested(string key)
    signal positionRequested(point next)
    signal placementChanged()
    signal focusRequested()

    property bool expanded: false
    property bool dragging: quickGrip.pressed
    property point dockPoint: quickChat.savedPosition
    readonly property bool onRight: quickChat.savedPosition.x >= .5
    Behavior on dockPoint {
        enabled: quickChat.motionEnabled && !quickChat.dragging
        PropertyAnimation { duration: 155; easing.type: Easing.OutCubic }
    }
    onDockPointChanged: quickChat.placementChanged()
    onDraggingChanged: scheduleCollapse()
    onPointerInsideChanged: scheduleCollapse()
    readonly property bool showingMessage: previews.count > 0
    flags: Qt.Tool | Qt.FramelessWindowHint
    width: Math.min(quickChat.gameWidth, expanded ? 280 : quickContent.implicitWidth)
    height: quickContent.implicitHeight
    color: "transparent"
    title: "弹幕"
    Material.theme: Material.Dark
    Material.accent: "#d5a355"
    Material.foreground: "#f4dec1"

    function reset() {
        expanded = false
        previews.clear()
        recentMessage.stop()
    }
    function scheduleCollapse() {
        if (expanded && !quickChat.pointerInside && !dragging) {
            if (!quickIdle.running) quickIdle.start()
        } else quickIdle.stop()
    }
    onExpandedChanged: scheduleCollapse()
    Timer {
        id: quickIdle
        interval: 680
        onTriggered: if (!quickChat.pointerInside && !quickChat.dragging) quickChat.expanded = false
    }

    Connections {
        target: quickChat.chat
        function onMessageAdded(name, text, key, mine) {
            if (!quickChat.joined)
                return
            if (previews.count === 3) previews.remove(0)
            previews.append({ sender: mine ? (quickChat.localName || "我") : name, previewText: text.replace(/\s+/g, " ").trim(),
                              previewKey: key, until: Date.now() + 5000 })
            recentMessage.start()
        }
    }
    ListModel { id: previews }
    Timer {
        id: recentMessage
        interval: 250
        repeat: true
        onTriggered: {
            while (previews.count && previews.get(0).until <= Date.now()) previews.remove(0)
            if (!previews.count) stop()
        }
    }
    Shortcut {
        sequence: "Esc"
        enabled: quickChat.expanded
        onActivated: quickChat.expanded = false
    }
    ColumnLayout {
        id: quickContent
        anchors.fill: parent
        spacing: 5
        clip: true
        Repeater {
            objectName: "spectateQuickChatPreviews"
            model: quickChat.showingMessage ? previews : null
            delegate: Button {
                required property string sender
                required property string previewText
                required property string previewKey
                Layout.alignment: quickChat.onRight ? Qt.AlignRight : Qt.AlignLeft
                Layout.minimumWidth: 0
                Layout.preferredWidth: Math.min(280, quickChat.gameWidth,
                    Math.min(86, senderMeasure.advanceWidth) + bodyMeasure.advanceWidth + leftPadding + rightPadding + 7)
                padding: 8
                Accessible.name: sender + "：" + previewText
                TextMetrics { id: senderMeasure; font: senderLabel.font; text: senderLabel.text }
                TextMetrics { id: bodyMeasure; font: bodyLabel.font; text: bodyLabel.text }
                background: SpectatePlate {
                    motionEnabled: quickChat.motionEnabled
                    corner: 7
                    flushLeft: quickChat.dockPoint.x === 0
                    flushRight: quickChat.dockPoint.x === 1
                    faceLight: quickChat.gameField
                    lit: parent.visualFocus || parent.hovered
                }
                contentItem: RowLayout {
                    spacing: 7
                    Label {
                        id: senderLabel
                        Layout.maximumWidth: 86
                        Layout.alignment: Qt.AlignVCenter
                        text: sender + "："
                        color: quickChat.gameGold
                        font.pixelSize: 12
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                    }
                    Label {
                        id: bodyLabel
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        Layout.alignment: Qt.AlignVCenter
                        text: previewText
                        textFormat: Text.PlainText
                        maximumLineCount: 2
                        wrapMode: Text.Wrap
                        elide: Text.ElideRight
                    }
                }
                onClicked: quickChat.messageRequested(previewKey)
            }
        }
        Item {
            Layout.alignment: quickChat.onRight ? Qt.AlignRight : Qt.AlignLeft
            Layout.preferredWidth: quickDisclosure.implicitWidth
            Layout.preferredHeight: quickDisclosure.implicitHeight
            SpectatePlate {
                motionEnabled: quickChat.motionEnabled
                anchors.fill: parent
                corner: 6
                flushLeft: quickChat.dockPoint.x === 0
                flushRight: quickChat.dockPoint.x === 1
                flushBottom: !quickChat.expanded && quickChat.dockPoint.y === 1
                lit: disclosure.visualFocus
                faceLight: disclosure.hovered ? quickChat.gameHover : quickChat.gameField
            }
            RowLayout {
                id: quickDisclosure
                anchors.fill: parent
                spacing: 0
                layoutDirection: quickChat.onRight ? Qt.RightToLeft : Qt.LeftToRight
                SpectatePanelGrip {
                    id: quickGrip
                    Layout.fillHeight: true
                    dockPoint: quickChat.dockPoint
                    panelWindow: quickChat
                    revealed: quickChat.pointerInside
                    placementArea: quickChat.placementArea
                    motionEnabled: quickChat.motionEnabled
                    onMoved: next => quickChat.positionRequested(next)
                }
                SpectateActionButton {
                    id: disclosure
                    objectName: "spectateQuickChatToggle"
                    motionEnabled: quickChat.motionEnabled
                    Layout.preferredWidth: quickChat.expanded || quickChat.pointerInside || visualFocus ? 113 : 32
                    Layout.preferredHeight: 36
                    padding: 0
                    text: quickChat.expanded ? "收起弹幕" : "展开弹幕"
                    Accessible.name: text
                    background: Item {}
                    contentItem: Item {
                        Row {
                            anchors.centerIn: parent
                            spacing: 4
                            IconImage {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 16
                                height: 16
                                source: Qt.resolvedUrl("../../icons/chevron.svg")
                                sourceSize.width: 16
                                sourceSize.height: 16
                                rotation: (quickChat.expanded ? 90 : -90) * (quickChat.onRight ? -1 : 1)
                                color: disclosure.hovered ? "#fff0b2" : "#eed0a2"
                            }
                            Label {
                                anchors.verticalCenter: parent.verticalCenter
                                visible: disclosure.width > 40
                                text: disclosure.text
                            }
                        }
                    }
                    onClicked: {
                        quickChat.expanded = !quickChat.expanded
                        if (quickChat.expanded) {
                            quickChat.focusRequested()
                            Qt.callLater(function() { if (quickChat.expanded) draft.forceActiveFocus() })
                        }
                    }
                }
            }
        }
        Label {
            visible: quickChat.expanded && (!!quickChat.draftError || quickChat.draftText.length >= 450)
            text: quickChat.draftError || quickChat.draftText.length + " / 500 字"
            color: quickChat.draftError || quickChat.draftText.length > 500 ? "#ffc098" : "#ddbd95"
        }
        RowLayout {
            visible: quickChat.expanded
            Layout.fillWidth: true
            spacing: 4
            opacity: quickChat.expanded ? 1 : 0
            Behavior on opacity {
                enabled: quickChat.motionEnabled
                NumberAnimation { duration: 115; easing.type: Easing.OutQuad }
            }
            TextField {
                id: draft
                objectName: "spectateQuickChatDraft"
                Layout.fillWidth: true
                Layout.preferredHeight: 40
                font.family: quickChat.fontFamily
                font.pixelSize: 15
                verticalAlignment: Text.AlignVCenter
                topPadding: 0
                bottomPadding: 0
                leftPadding: 12
                rightPadding: 10
                topInset: 0
                bottomInset: 0
                leftInset: 0
                rightInset: 0
                clip: true
                text: quickChat.draftText
                placeholderText: activeFocus ? "" : "说点什么…"
                Accessible.name: "快捷房间消息"
                onTextEdited: quickChat.editDraft(text)
                onAccepted: quickChat.sendRequested()
                background: Rectangle {
                    radius: 7
                    topLeftRadius: 0
                    bottomLeftRadius: 0
                    bottomRightRadius: 0
                    color: draft.activeFocus ? quickChat.gameInk : draft.hovered ? quickChat.gameHover : quickChat.gameField
                    border.color: draft.activeFocus ? quickChat.gameGold : quickChat.gameEdge
                }
            }
            SpectateRoomIcon {
                motionEnabled: quickChat.motionEnabled
                glyph: "send"
                text: "发送消息"
                compactIcon: true
                Layout.alignment: Qt.AlignVCenter
                Layout.preferredWidth: 40
                Layout.preferredHeight: 40
                padding: 0
                opacity: quickChat.pointerInside || draft.activeFocus || visualFocus ? 1 : 0
                enabled: opacity > 0 && quickChat.canSend
                background: Rectangle { radius: 9; color: "#f039291f" }
                onClicked: quickChat.sendRequested()
            }
        }
    }
}
