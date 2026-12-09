import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../controls"

Flickable {
    id: settings
    required property color settingsInk
    required property color settingsAmber
    required property color gameGold
    required property bool motionEnabled
    required property int rowSpacing
    required property bool devicesListed
    property string gameWindow: ""
    required property bool hosting
    required property var practiceChoices
    required property bool canAddPractice
    required property bool practiceAvailable
    required property int selectedPractice
    required property string laserShortcut
    required property string enchantShortcut
    required property string activeShortcut
    required property string shortcutError
    required property real maxGameVolume
    required property var recordResolutions
    required property var shareResolutions
    required property var shareFrameRates
    required property var shareBitrates
    required property var recordFormats
    required property string testVersion
    required property bool canCheckUpdate
    required property string updateMessage
    required property var call
    required property var preferences
    property bool showUninstall: false
    property bool canUninstall: false
    readonly property real fieldLabelWidth: Math.min(128, settingsContent.width * .41)
    property string diagnosticsMessage: ""
    property string nicknameStatus: ""
    signal chooseRecordingFolder()
    signal nicknameEdited(string nickname)
    signal nicknameCommitted(string nickname)
    signal requestNewPractice()
    signal selectPractice(int slot)
    signal showPractice()
    signal toggleShortcutCapture(string kind)
    signal checkUpdate()
    signal requestUninstall()

    function resetNickname() {
        settingsName.text = call.name
    }

    onVisibleChanged: diagnosticsMessage = ""

    anchors.fill: parent
    anchors.margins: 15
    clip: true
    contentWidth: width
    boundsBehavior: Flickable.StopAtBounds
    contentHeight: settingsContent.implicitHeight
    ScrollBar.vertical: ScrollBar {
        id: settingsScrollbar
        policy: ScrollBar.AlwaysOn
        implicitWidth: 10
        padding: 0
        minimumSize: Math.min(1, 24 / Math.max(1, height))
        interactive: size < 1
        Accessible.name: "观战设置滚动条"
        background: Rectangle {
            radius: 2
            color: "#402919"
        }
        contentItem: Rectangle {
            visible: settingsScrollbar.interactive
            radius: 3
            color: settingsScrollbar.pressed || settingsScrollbar.hovered ? "#e3a05a" : "#d18b43"
        }
    }
    ColumnLayout {
        id: settingsContent
        width: Math.max(0, parent.width - settingsScrollbar.width - 10)
        spacing: 6
        SettingsHeading { text: "声音" }
        VolumeRow {
            label: "房间人声音量"
            maximum: call.maxVolume
            level: call.roomVoiceVolume
            onMoved: level => preferences.roomVoiceVolume = level
        }
        VolumeRow {
            label: "游戏播放音量"
            maximum: settings.maxGameVolume
            level: call.shareVolume
            onMoved: level => call.shareVolume = level
        }
        SettingsHeading { text: "个人与设备" }
        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 16
            rowSpacing: settings.rowSpacing
            FieldLabel { text: "你的昵称" }
            TextField {
                id: settingsName
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.preferredHeight: 40
                maximumLength: 32
                leftPadding: 12
                rightPadding: 12
                color: settings.settingsInk
                font.weight: Font.DemiBold
                selectByMouse: true
                Accessible.name: "你的昵称"
                onTextEdited: settings.nicknameEdited(text)
                onEditingFinished: settings.nicknameCommitted(text)
                background: Plate {
                    corner: 6
                    lit: settingsName.activeFocus || settingsName.hovered
                    faceLight: "#b5333031"
                    faceDark: "#ed201b1b"
                }
            }
            FieldLabel { text: "麦克风" }
            DevicePicker {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                devices: call.microphoneDevices
                selected: call.microphoneDevice
                onChosen: id => call.microphoneDevice = id
            }
            FieldLabel { text: "耳机／扬声器" }
            DevicePicker {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                devices: call.speakerDevices
                selected: call.speakerDevice
                onChosen: id => call.speakerDevice = id
            }
            FieldLabel { text: "摄像头" }
            DevicePicker {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                devices: call.cameraDevices
                selected: call.cameraDevice
                onChosen: id => call.cameraDevice = id
            }
        }
        Label {
            visible: !!settings.nicknameStatus
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: settings.nicknameStatus
        }
        Label {
            visible: settings.devicesListed && !call.microphoneDevices.length &&
                !call.speakerDevices.length && !call.cameraDevices.length && !call.deviceFailures
            text: "未发现可另选的设备"
        }
        Label {
            visible: !!call.deviceFailures
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: "部分设备检测失败。可使用系统默认，或重新检测。"
        }
        Action {
            visible: !!call.deviceFailures
            text: "重新检测"
            onClicked: call.listDevices()
        }
        SettingsHeading { text: "观看" }
        Repeater {
            model: ["laser", "enchant"]
            delegate: RowLayout {
                id: shortcutRow
                required property string modelData
                readonly property bool isLaser: modelData === "laser"
                readonly property string label: isLaser ? "激光笔快捷键" : "附魔快捷键"
                readonly property string binding: isLaser ? settings.laserShortcut : settings.enchantShortcut
                readonly property bool capturing: settings.activeShortcut === modelData
                Layout.fillWidth: true
                spacing: 12
                SettingsLabel {
                    Layout.fillWidth: true
                    text: shortcutRow.label
                    wrapMode: Text.Wrap
                }
                Action {
                    Layout.minimumWidth: 74
                    Layout.maximumWidth: shortcutRow.width * .62
                    Layout.preferredHeight: 38
                    highlighted: shortcutRow.capturing
                    Accessible.name: shortcutRow.label + "，" + text
                    text: shortcutRow.capturing
                        ? (settings.shortcutError || "按下 1–2 个键，松开保存")
                        : shortcutRow.binding
                    onClicked: {
                        settings.toggleShortcutCapture(shortcutRow.modelData)
                        if (settings.activeShortcut) forceActiveFocus()
                    }
                }
            }
        }
        SettingsCheck {
            text: "显示他人的标记"
            checked: preferences.showRoomMarks
            onToggled: next => preferences.showRoomMarks = next
        }
        SettingsCheck {
            text: "悬停查看物品说明"
            checked: preferences.inspectCards
            onToggled: next => preferences.inspectCards = next
        }
        SettingsCheck {
            text: "观看时显示播放帧率"
            checked: preferences.showFps
            onToggled: next => preferences.showFps = next
        }
        SettingsCheck {
            text: "放大画面时增强文字清晰度"
            checked: preferences.textClarity
            onToggled: next => preferences.textClarity = next
        }
        SettingsCheck {
            text: "镜像本地摄像头画面"
            checked: preferences.mirrorSelf
            onToggled: next => preferences.mirrorSelf = next
        }
        SettingsHeading { text: "共享" }
        RowLayout {
            Layout.fillWidth: true
            spacing: 16
            FieldLabel { text: "共享帧率" }
            Picker {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Accessible.name: "共享帧率"
                choices: settings.shareFrameRates
                defaultChoice: "60"
                selected: String(call.spectateShareFrameRate)
                onChosen: id => call.changeSpectateShareFrameRate(Number(id))
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 16
            FieldLabel { text: "下次共享画质" }
            Picker {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Accessible.name: "下次共享画质"
                choices: settings.shareResolutions
                defaultChoice: "1440"
                selected: preferences.sharingResolution
                onChosen: id => preferences.sharingResolution = id
            }
        }
        RowLayout {
            visible: settings.shareBitrates.length > 0
            Layout.fillWidth: true
            spacing: 16
            FieldLabel { text: "下次 2K 码率上限" }
            Picker {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Accessible.name: "下次 2K 码率上限"
                choices: settings.shareBitrates
                defaultChoice: "8"
                selected: preferences.sharingBitrate
                onChosen: id => preferences.sharingBitrate = id
            }
        }
        SettingsHeading { text: "录制" }
        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 16
            rowSpacing: settings.rowSpacing
            FieldLabel { text: "房主录制分辨率" }
            Picker {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Accessible.name: "房主录制分辨率"
                enabled: !call.recording.length
                choices: settings.recordResolutions
                defaultChoice: "1080"
                selected: preferences.recordingResolution
                onChosen: id => preferences.recordingResolution = id
            }
            FieldLabel { text: "录像格式" }
            Picker {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Accessible.name: "录像格式"
                enabled: !call.recording.length
                choices: settings.recordFormats
                defaultChoice: "mp4"
                selected: preferences.recordingFileType
                onChosen: id => preferences.recordingFileType = id
            }
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: "观众的录像以收到的画面为准。"
        }
        RowLayout {
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                elide: Text.ElideMiddle
                text: preferences.recordingFolder.toString() || "Windows 视频"
            }
            Action { text: "更改目录"; onClicked: settings.chooseRecordingFolder() }
            Action { visible: !!call.recorded; text: "打开录像目录"; onClicked: call.showRecorded() }
        }
        SettingsCheck {
            text: "录制房间语音"
            checked: preferences.recordRoomVoice
            onToggled: next => preferences.recordRoomVoice = next
        }
        SettingsCheck {
            text: "录制游戏声音"
            checked: preferences.recordGameSound
            onToggled: next => preferences.recordGameSound = next
        }
        SettingsCheck {
            text: "观众离开提示音"
            checked: preferences.leaveSound
            onToggled: next => preferences.leaveSound = next
        }
        SettingsHeading { text: "更新" }
        RowLayout {
            Layout.fillWidth: true
            Label { Layout.fillWidth: true; text: settings.testVersion }
            Action {
                text: "检查测试版更新"
                enabled: settings.canCheckUpdate
                onClicked: settings.checkUpdate()
            }
        }
        Label {
            visible: text.length > 0
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: settings.updateMessage
        }
        SettingsHeading { visible: settings.practiceAvailable; text: "本机测试" }
        RowLayout {
            visible: settings.practiceAvailable
            Layout.fillWidth: true
            SettingsLabel { text: "单机联调"; Layout.fillWidth: true }
            Action {
                text: "新增虚拟观众"
                enabled: settings.canAddPractice
                onClicked: settings.requestNewPractice()
            }
        }
        RowLayout {
            visible: settings.practiceAvailable && settings.practiceChoices.length > 0
            Layout.fillWidth: true
            SettingsLabel { text: "观众身份" }
            Picker {
                Layout.fillWidth: true
                Accessible.name: "虚拟观众身份"
                choices: settings.practiceChoices
                selected: String(settings.selectedPractice)
                onChosen: slot => settings.selectPractice(Number(slot))
            }
            Action {
                text: "切换视角"
                onClicked: settings.showPractice()
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 9
            SettingsHeading { Layout.topMargin: 0; text: "诊断" }
            Action {
                visible: settings.gameWindow.length > 0
                text: "检测游戏声音"
                onClicked: settings.diagnosticsMessage =
                    settings.call.diagnoseGameSound(settings.gameWindow)
            }
            Action {
                text: "复制日志"
                onClicked: settings.diagnosticsMessage =
                    settings.call.copySpectateDiagnostics(settings.testVersion, settings.hosting)
                    ? "日志已复制" : "暂无可复制的日志"
            }
        }
        Label {
            visible: text.length > 0
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: settings.diagnosticsMessage
        }
        Label {
            visible: settings.hosting
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: "Alt+Shift+S 聚焦共享条，Alt+Shift+D 聚焦通话面板。将指针放在本机面板上按 Alt+Shift+P 可复制面板截图。"
        }
        Action {
            visible: settings.showUninstall
            enabled: settings.canUninstall
            Layout.fillWidth: true
            Layout.topMargin: 16
            Layout.preferredHeight: 46
            destructive: true
            text: "卸载插件"
            onClicked: settings.requestUninstall()
        }
    }

    component VolumeRow: RowLayout {
        id: volumeRow
        required property string label
        required property real maximum
        required property real level
        signal moved(real level)
        Layout.fillWidth: true
        FieldLabel { text: volumeRow.label }
        Slider {
            id: settingsVolume
            Layout.fillWidth: true
            from: 0
            to: volumeRow.maximum
            stepSize: 0.05
            value: volumeRow.level
            onMoved: volumeRow.moved(value)
            Accessible.name: volumeRow.label
            implicitHeight: 34
            background: Plate {
                x: settingsVolume.leftPadding
                y: (settingsVolume.height - height) / 2
                width: settingsVolume.availableWidth
                height: 10
                corner: 4
                lit: settingsVolume.visualFocus
                faceLight: "#38261b"
                faceDark: "#241a14"
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    x: 3
                    width: Math.max(0, (parent.width - 6) * settingsVolume.visualPosition)
                    height: 4
                    radius: 1
                    gradient: Gradient {
                        GradientStop { position: 0; color: "#ffc06d" }
                        GradientStop { position: 1; color: "#b96728" }
                    }
                }
            }
            handle: Rectangle {
                x: settingsVolume.leftPadding + settingsVolume.visualPosition * (settingsVolume.availableWidth - width)
                y: (settingsVolume.height - height) / 2
                width: 21
                height: 21
                radius: width / 2
                gradient: Gradient {
                    GradientStop { position: 0; color: settingsVolume.hovered ? "#ffe9a6" : "#e4b366" }
                    GradientStop { position: 1; color: "#935720" }
                }
                border.color: settingsVolume.visualFocus ? "#fff1b9" : "#67391d"
                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 3
                    radius: width / 2
                    gradient: Gradient {
                        GradientStop { position: 0; color: settingsVolume.pressed ? "#93daef" : "#559fcb" }
                        GradientStop { position: 1; color: "#234b66" }
                    }
                }
            }
        }
        Label {
            Layout.preferredWidth: 43
            horizontalAlignment: Text.AlignRight
            text: Math.round(settingsVolume.value * 100) + "%"
            color: settings.settingsInk
        }
    }

    component DevicePicker: Picker {
        required property var devices
        choices: [{ id: "", name: "系统默认" }].concat(devices)
    }

    component SettingsHeading: Label {
        Layout.fillWidth: true
        Layout.topMargin: 13
        font.pixelSize: 17
        font.bold: true
        color: "#ffd2a1"
    }

    component SettingsLabel: Label {
        font.pixelSize: 15
        font.weight: Font.DemiBold
        color: settings.settingsAmber
    }

    component FieldLabel: SettingsLabel {
        Layout.minimumWidth: settings.fieldLabelWidth
        Layout.maximumWidth: settings.fieldLabelWidth
        wrapMode: Text.Wrap
    }

    component SettingsCheck: RowLayout {
        id: setting
        property string text
        property bool checked
        signal toggled(bool next)
        Layout.fillWidth: true
        SettingsLabel {
            Layout.fillWidth: true
            text: setting.text
            wrapMode: Text.Wrap
        }
        Action {
            Layout.preferredWidth: 57
            checkable: true
            checked: setting.checked
            text: setting.checked ? "开" : "关"
            Accessible.name: setting.text
            onToggled: setting.toggled(checked)
            background: Plate {
                corner: 6
                lit: parent.hovered || parent.visualFocus
                enamel: setting.checked
                pressed: parent.down
                faceLight: "#46372d"
                faceDark: "#211c1a"
            }
        }
    }

    component Picker: SpectateSettingsPicker {
        settingsInk: settings.settingsInk
        gameGold: settings.gameGold
        motionEnabled: settings.motionEnabled
    }

    component Plate: SpectatePlate { motionEnabled: settings.motionEnabled }
    component Action: SpectateActionButton { motionEnabled: settings.motionEnabled }

}
