import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: sheet
    objectName: "watchBar"
    required property string code
    required property string nickname
    required property bool audioAvailable
    required property bool microphoneStarting
    required property bool muted
    required property bool camera
    required property bool camerasAvailable
    required property bool showCameras
    required property bool fillScreen
    required property bool full
    required property bool inRoom
    signal copyCode()
    signal editNickname()
    signal toggleMic()
    signal toggleCamera()
    signal toggleCameras()
    signal toggleFit()
    signal enterFullScreen()
    signal leaveRoom()

    modal: true
    padding: 12
    width: Math.min(parent.width, 460)
    height: Math.min(parent.height - 8, rows.implicitHeight + 124)
    x: Math.round((parent.width - width) / 2)
    y: parent.height - height
    background: Rectangle { color: "#1b2a27"; radius: 19; border.color: "#3d5650" }

    component ActionRow: ItemDelegate {
        id: row
        required property string detail
        property bool active: false
        Layout.fillWidth: true
        implicitHeight: 46
        leftPadding: 13
        rightPadding: 13
        Accessible.description: detail
        background: Rectangle {
            radius: 8
            color: row.down || row.visualFocus ? "#35534a" : "#233631"
        }
        contentItem: RowLayout {
            spacing: 10
            Label {
                Layout.fillWidth: true
                text: row.text
                color: row.enabled ? "#f1f7f4" : "#859994"
                font.pixelSize: 15
                elide: Text.ElideRight
            }
            Label {
                Layout.maximumWidth: Math.max(80, row.width * .46)
                text: row.detail
                color: row.active ? "#9ce4cf" : "#abbfb6"
                font.pixelSize: 13
                elide: Text.ElideRight
            }
        }
    }

    contentItem: ColumnLayout {
        spacing: 8
        RowLayout {
            Layout.leftMargin: 4
            Label {
                Layout.fillWidth: true
                text: "观战菜单"
                font.pixelSize: 19
                font.bold: true
            }
            MobileButton { compact: true; text: "完成"; onClicked: sheet.close() }
        }
        ScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            clip: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ColumnLayout {
                id: rows
                width: scroll.availableWidth
                spacing: 4
                ActionRow { text: "我的昵称"; detail: sheet.nickname; onClicked: sheet.editNickname() }
                ActionRow { text: "复制房间码"; detail: sheet.code; onClicked: sheet.copyCode() }
                Item { Layout.preferredHeight: 4 }
                ActionRow {
                    visible: sheet.audioAvailable
                    enabled: sheet.inRoom
                    text: "麦克风"; detail: sheet.microphoneStarting ? "正在开启 · 可取消" : sheet.muted ? "已关闭" : "已开启"
                    active: !sheet.muted && !sheet.microphoneStarting
                    onClicked: sheet.toggleMic()
                }
                ActionRow {
                    enabled: sheet.inRoom
                    text: "摄像头"; detail: sheet.camera ? "已开启" : "已关闭"
                    active: sheet.camera
                    onClicked: sheet.toggleCamera()
                }
                ActionRow {
                    visible: sheet.camerasAvailable
                    text: "成员视频"; detail: sheet.showCameras ? "已显示" : "已隐藏"
                    active: sheet.showCameras
                    onClicked: sheet.toggleCameras()
                }
                Item { Layout.preferredHeight: 4 }
                ActionRow {
                    text: "画面适配"; detail: sheet.fillScreen ? "铺满画面" : "完整画面"
                    onClicked: sheet.toggleFit()
                }
                ActionRow { visible: !sheet.full; text: "进入全屏"; detail: ""; onClicked: sheet.enterFullScreen() }
            }
        }
        Button {
            id: leave
            Layout.fillWidth: true
            implicitHeight: 44
            text: "退出房间"
            background: Rectangle { radius: 10; color: leave.down || leave.visualFocus ? "#633c38" : "#482c2b" }
            contentItem: Label {
                text: leave.text; color: "#ffbfb8"; horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter; font.pixelSize: 15; font.bold: true
            }
            onClicked: sheet.leaveRoom()
        }
    }
}
