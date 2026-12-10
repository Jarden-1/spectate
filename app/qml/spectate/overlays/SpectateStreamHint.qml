import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../controls"

Pane {
    id: hint

    required property string windowTitle
    required property bool motionEnabled
    signal dismissed()
    signal disabled()

    padding: 12
    background: Rectangle {
        radius: 8
        color: "#352317"
        border.color: "#9c682f"
    }
    contentItem: ColumnLayout {
        spacing: 6
        Label {
            Layout.fillWidth: true
            color: "#ffd18f"
            font.bold: true
            text: "检测到直播软件正在运行"
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: "#f6dfbf"
            text: "在窗口采集中选择「%1」。要显示全部浮窗，请使用显示器采集。"
                .arg(hint.windowTitle)
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight
            SpectateActionButton {
                objectName: "disableStreamHint"
                motionEnabled: hint.motionEnabled
                text: "不再提示"
                onClicked: hint.disabled()
            }
            SpectateActionButton {
                objectName: "dismissStreamHint"
                motionEnabled: hint.motionEnabled
                text: "关闭"
                onClicked: hint.dismissed()
            }
        }
    }
}
