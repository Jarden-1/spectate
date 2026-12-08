import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../controls"

ColumnLayout {
    id: editor
    property alias draft: nickname.text
    property bool pending: false
    property bool motionEnabled: true
    property string error: ""
    readonly property bool canSubmit: !pending && !nickname.inputMethodComposing && !!draft.trim()
    signal submitted(string name)
    signal canceled()
    signal edited()

    Layout.fillWidth: true

    function focusDraft() {
        nickname.forceActiveFocus()
        nickname.selectAll()
    }

    function submit() {
        if (canSubmit) submitted(draft.trim())
    }

    TextField {
        id: nickname
        objectName: "memberNickname"
        Layout.fillWidth: true
        Layout.preferredHeight: 40
        maximumLength: 32
        enabled: !editor.pending
        Accessible.name: "昵称"
        onAccepted: editor.submit()
        onTextEdited: editor.edited()
    }
    Label {
        visible: !!editor.error
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        text: editor.error
    }
    RowLayout {
        Layout.alignment: Qt.AlignRight
        SpectateActionButton {
            text: "取消"
            enabled: !editor.pending
            motionEnabled: editor.motionEnabled
            onClicked: editor.canceled()
        }
        SpectateActionButton {
            objectName: "saveMemberNickname"
            text: editor.pending ? "正在保存…" : "保存"
            highlighted: true
            enabled: editor.canSubmit
            motionEnabled: editor.motionEnabled
            onClicked: editor.submit()
        }
    }
}
