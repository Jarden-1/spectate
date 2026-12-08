import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Ratcast.Call
import "../controls"

ColumnLayout {
    id: membersPanel
    required property CallController controller
    required property bool hosting
    required property int roomCount
    required property int roomLimit
    required property int memberCount
    required property bool canChangeLimit
    required property bool speakerAvailable
    required property string watchedPeer
    required property bool canRenameMembers
    required property var roomDisplayName
    required property bool motionEnabled
    required property color settingsInk
    required property color gameGold

    signal limitRequested(int limit)
    signal hideRequested()
    signal nicknameRequested(string peer, string name, bool own)
    signal cameraRequested(string peer, string name)
    signal removeRequested(string peer)

    component RosterIcon: SpectateRoomIcon { motionEnabled: membersPanel.motionEnabled }
    spacing: 6

    component RosterIdentity: RowLayout {
        id: identity
        required property string nickname
        required property string detail
        property bool speaking: false
        spacing: 9

        Rectangle {
            Layout.preferredWidth: 30
            Layout.preferredHeight: 30
            radius: 7
            color: identity.speaking ? "#5c4229" : "#422f23"
            border.color: identity.speaking ? membersPanel.gameGold : "#806148"
            Label {
                anchors.centerIn: parent
                text: identity.nickname.trim().slice(0, 1).toUpperCase()
                color: membersPanel.settingsInk
                font.bold: true
                Accessible.ignored: true
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            spacing: 1
            Label {
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: identity.nickname
                textFormat: Text.PlainText
                color: membersPanel.settingsInk
                font.bold: true
                ToolTip.visible: truncated && nameHover.hovered
                ToolTip.text: text
                ToolTip.delay: 500
                HoverHandler { id: nameHover }
            }
            Label {
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: identity.detail
                color: identity.speaking ? membersPanel.gameGold : "#d4b696"
                font.pixelSize: 12
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Label {
            visible: !membersPanel.hosting
            text: "房间成员  " + Math.max(membersPanel.roomCount, membersPanel.memberCount + 1) + " / " + membersPanel.roomLimit
            font.bold: true
            color: membersPanel.gameGold
        }
        SpectateRoomLimitPicker {
            visible: membersPanel.hosting
            live: true
            roomCount: membersPanel.roomCount
            roomLimit: membersPanel.roomLimit
            selectedLimit: membersPanel.roomLimit
            canChange: membersPanel.canChangeLimit
            motionEnabled: membersPanel.motionEnabled
            settingsInk: membersPanel.settingsInk
            gameGold: membersPanel.gameGold
            onLimitRequested: limit => membersPanel.limitRequested(limit)
        }
        Item { Layout.fillWidth: true }
        RosterIcon {
            compactIcon: true
            glyph: "x"
            text: "关闭成员列表"
            onClicked: membersPanel.hideRequested()
        }
    }

    ListView {
        id: memberList
        readonly property int rowHeight: 44
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.preferredHeight: Math.min(4, membersPanel.memberCount + 1) * rowHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: membersPanel.controller.members
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

        header: RowLayout {
            width: Math.max(0, memberList.width - 12)
            height: memberList.rowHeight
            spacing: 6
            RosterIdentity {
                Layout.fillWidth: true
                nickname: membersPanel.roomDisplayName(membersPanel.controller.spectatePeerId(), membersPanel.controller.name || "我")
                speaking: membersPanel.controller.speaking && !membersPanel.controller.muted
                detail: (membersPanel.hosting ? "你 · 房主" : "你 · 观众") +
                    (membersPanel.controller.muted ? " · 已静音" : speaking ? " · 正在发言" : "")
            }
            SpectateActionButton {
                motionEnabled: membersPanel.motionEnabled
                text: "改名"
                Accessible.name: "修改自己的昵称"
                onClicked: membersPanel.nicknameRequested(membersPanel.controller.spectatePeerId(), membersPanel.controller.name, true)
            }
        }
        delegate: RowLayout {
            id: memberRow
            required property string name
            required property string peer
            required property string peerId
            readonly property string displayName: membersPanel.roomDisplayName(peerId, name || peer)
            required property bool speaking
            required property bool reconnecting
            required property bool muted
            required property bool camera
            required property bool cameraShown
            width: Math.max(0, memberList.width - 12)
            height: memberList.rowHeight
            spacing: 6

            RosterIdentity {
                Layout.fillWidth: true
                nickname: memberRow.displayName
                speaking: memberRow.speaking && !memberRow.reconnecting
                detail: (memberRow.peerId === membersPanel.watchedPeer ? "房主" : "观众") +
                    (memberRow.reconnecting ? " · 重连中" : speaking ? " · 正在发言"
                        : memberRow.muted ? " · 已静音" : "")
            }
            RosterIcon {
                visible: membersPanel.speakerAvailable && memberRow.camera && memberRow.cameraShown
                compactIcon: true
                glyph: "video"
                text: "查看 " + (memberRow.displayName) + " 的摄像头"
                onClicked: membersPanel.cameraRequested(memberRow.peerId, memberRow.displayName)
            }
            RosterIcon {
                visible: membersPanel.hosting
                compactIcon: true
                glyph: "ellipsis"
                text: "管理 " + (memberRow.displayName)
                onClicked: memberActions.open()
                Menu {
                    id: memberActions
                    x: parent.width - width
                    y: -height
                    MenuItem {
                        text: "修改房内昵称"
                        visible: membersPanel.canRenameMembers
                        height: visible ? implicitHeight : 0
                        onTriggered: membersPanel.nicknameRequested(memberRow.peerId, memberRow.displayName, false)
                    }
                    MenuItem {
                        text: "移出房间"
                        onTriggered: membersPanel.removeRequested(memberRow.peerId)
                    }
                }
            }
        }
    }
    Label {
        visible: !membersPanel.hosting && membersPanel.memberCount === 0
        color: "#d4b696"
        text: "正在连接房主"
    }
}
