import QtQuick
import QtQuick.Layouts
import QtQuick.Dialogs
import Ratcast.Call
import "../controls"

RowLayout {
    id: actions
    required property CallController controller
    required property bool hosting
    required property bool frameAvailable
    required property bool motionEnabled
    signal hintEntered(Item command)
    signal hintExited(Item command)
    signal recordRequested()

    component ToolbarIcon: SpectateRoomIcon {
        id: command
        motionEnabled: actions.motionEnabled
        onWantsToolbarHintChanged: if (wantsToolbarHint) actions.hintEntered(command)
            else actions.hintExited(command)
    }

    MessageDialog {
        id: compatibilityConfirmation
        title: "开启兼容音频采集"
        text: "请让游戏使用 Windows 默认输出设备。观众会听到该设备上的所有声音。"
        informativeText: "共享期间，房主的观战声音播放会暂停，麦克风仍可使用。关闭游戏声音共享后恢复播放。"
        buttons: MessageDialog.Ok | MessageDialog.Cancel
        onAccepted: if (actions.hosting) actions.controller.setGameSound(true)
    }

    spacing: 2
    ToolbarIcon {
        glyph: actions.controller.muted ? "mic-off" : "mic"
        text: actions.controller.muted ? "打开麦克风" : "关闭麦克风"
        compactIcon: true
        toolbarAction: true
        microphoneLevel: actions.controller.muted ? 0 : actions.controller.microphoneLevel
        selected: !actions.controller.muted
        onClicked: actions.controller.muted = !actions.controller.muted
    }
    ToolbarIcon {
        glyph: actions.controller.camera ? "video" : "video-off"
        text: actions.controller.camera ? "关闭摄像头" : "打开摄像头"
        compactIcon: true
        toolbarAction: true
        selected: actions.controller.camera
        onClicked: actions.controller.camera = !actions.controller.camera
    }
    Rectangle {
        Layout.preferredWidth: 1
        Layout.preferredHeight: 22
        Layout.leftMargin: 4
        Layout.rightMargin: 4
        color: "#805a38"
    }
    ToolbarIcon {
        glyph: actions.controller.recording.length ? "square" : "circle-dot"
        text: actions.controller.recording.length ? "停止录制 · " + actions.controller.recordingTime + " 秒" : "开始录制"
        compactIcon: true
        toolbarAction: true
        selected: actions.controller.recording.length > 0
        enabled: !!actions.controller.recording.length || actions.controller.sharing || actions.frameAvailable
        onClicked: actions.controller.recording.length ? actions.controller.stopRecording()
            : actions.recordRequested()
    }
    ToolbarIcon {
        visible: actions.hosting
        glyph: actions.controller.gameSound ? "volume-2" : "volume-x"
        text: actions.controller.gameSound ? "关闭游戏声音共享"
            : actions.controller.gameSoundCompatibility ? "开启兼容音频采集" : "共享游戏声音"
        compactIcon: true
        toolbarAction: true
        selected: actions.controller.gameSound
        onClicked: {
            if (!actions.controller.gameSound && actions.controller.gameSoundCompatibility)
                compatibilityConfirmation.open()
            else actions.controller.setGameSound(!actions.controller.gameSound)
        }
    }
    ToolbarIcon {
        visible: actions.controller.recorded.length > 0
        glyph: "folder-open"
        text: "打开录制目录"
        compactIcon: true
        toolbarAction: true
        onClicked: actions.controller.showRecorded()
    }
}
