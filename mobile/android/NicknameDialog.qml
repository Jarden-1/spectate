import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: dialog
    objectName: "nicknameDialog"
    required property var session
    property bool pending: false
    property string errorText: ""
    modal: true
    padding: 16
    width: Math.min(350, parent.width - 24)
    height: Math.min(parent.height - 8, form.implicitHeight + 32)
    anchors.centerIn: parent
    closePolicy: pending ? Popup.NoAutoClose : Popup.CloseOnEscape | Popup.CloseOnPressOutside
    background: Rectangle { radius: 16; color: "#1b2a27"; border.color: "#415852" }

    function edit(name) {
        field.text = name
        errorText = ""
        open()
    }
    function submit() {
        const name = field.text.trim()
        if (!name || pending || field.inputMethodComposing) return
        pending = true
        errorText = ""
        Qt.inputMethod.hide()
        session.saveNickname(name)
    }
    onOpened: { field.forceActiveFocus(); field.selectAll() }
    onClosed: Qt.inputMethod.hide()
    Connections {
        target: dialog.session
        function onNicknameFinished(name, error) {
            dialog.pending = false
            dialog.errorText = error
            if (!error && name.length) dialog.close()
        }
    }

    contentItem: ScrollView {
        id: scroll
        contentWidth: availableWidth
        clip: true
        ColumnLayout {
            id: form
            width: scroll.availableWidth
            spacing: 10
            Label { text: "修改昵称"; font.pixelSize: 19; font.bold: true }
            TextField {
                id: field
                objectName: "nicknameField"
                Layout.fillWidth: true
                Layout.preferredHeight: 44
                enabled: !dialog.pending
                maximumLength: 32
                placeholderText: "输入昵称"
                Accessible.name: placeholderText
                inputMethodHints: Qt.ImhNoPredictiveText
                onAccepted: dialog.submit()
            }
            Label {
                visible: dialog.errorText.length > 0
                Layout.fillWidth: true
                text: dialog.errorText
                wrapMode: Text.Wrap
                color: "#ffbfb8"
            }
            RowLayout {
                Item { Layout.fillWidth: true }
                MobileButton { compact: true; enabled: !dialog.pending; text: "取消"; onClicked: dialog.close() }
                MobileButton {
                    compact: true
                    primary: true
                    enabled: !dialog.pending && field.text.trim().length > 0
                    text: dialog.pending ? "保存中…" : "保存"
                    onClicked: dialog.submit()
                }
            }
        }
    }
}
