import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../controls"

ColumnLayout {
    id: updatePanel
    required property string page
    required property color settingsInk
    required property string testVersion
    required property string offeredVersion
    required property string updateMessage
    required property bool editingOwnNickname
    required property bool nicknamePending
    required property string nicknameError
    required property bool motionEnabled
    property alias nicknameDraft: nicknameEditor.draft
    property alias skipUpdateReminder: stopUpdateReminder.checked
    signal nicknameSubmitted(string nickname)
    signal nicknameEdited()
    signal closeRequested()
    signal updateRequested()
    signal uninstallRequested()

    function focusNickname() { nicknameEditor.focusDraft() }

    component PanelButton: SpectateActionButton { motionEnabled: updatePanel.motionEnabled }

    spacing: 10
    Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        color: updatePanel.settingsInk
        font.pixelSize: 15
        text: updatePanel.page === "update"
            ? updatePanel.testVersion + " → " + updatePanel.offeredVersion + "\n可在后台静默下载，退出游戏后自动安装。"
            : updatePanel.page === "uninstall"
              ? "退出游戏后将删除观战插件目录。请先移出保存在该目录里的个人文件。"
              : updatePanel.page === "nickname"
                ? (updatePanel.editingOwnNickname ? "保存后会更新你的个人昵称。" : "此昵称只在当前房间显示。")
                : updatePanel.updateMessage
    }
    SpectateNicknameEditor {
        id: nicknameEditor
        visible: updatePanel.page === "nickname"
        pending: updatePanel.nicknamePending
        error: updatePanel.nicknameError
        motionEnabled: updatePanel.motionEnabled
        onSubmitted: nickname => updatePanel.nicknameSubmitted(nickname)
        onCanceled: updatePanel.closeRequested()
        onEdited: updatePanel.nicknameEdited()
    }
    CheckBox {
        id: stopUpdateReminder
        visible: updatePanel.page === "update"
        implicitHeight: 36
        text: "不再提示此版本"
    }
    RowLayout {
        Layout.alignment: Qt.AlignRight
        visible: updatePanel.page === "update"
        spacing: 10
        PanelButton {
            Layout.preferredWidth: 120
            Layout.preferredHeight: 42
            font.pixelSize: 15
            highlighted: true
            text: "下载更新"
            onClicked: updatePanel.updateRequested()
        }
        PanelButton {
            Layout.preferredWidth: 104
            Layout.preferredHeight: 42
            font.pixelSize: 15
            text: "稍后"
            onClicked: updatePanel.closeRequested()
        }
    }
    RowLayout {
        Layout.alignment: Qt.AlignRight
        visible: updatePanel.page === "uninstall"
        spacing: 10
        PanelButton {
            Layout.preferredWidth: 104
            Layout.preferredHeight: 42
            font.pixelSize: 15
            text: "取消"
            onClicked: updatePanel.closeRequested()
        }
        PanelButton {
            Layout.preferredWidth: 120
            Layout.preferredHeight: 42
            font.pixelSize: 15
            destructive: true
            text: "确认卸载"
            onClicked: updatePanel.uninstallRequested()
        }
    }
}
