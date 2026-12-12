import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ScrollView {
    id: lobby
    required property var page
    signal editName()
    signal checkUpdates()

    clip: true
    contentWidth: availableWidth
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    readonly property bool wide: availableWidth >= 680 && !page.host
    readonly property bool busy: page.connecting || page.leaving
    readonly property bool sharing: page.call.sharing
    onVisibleChanged: if (visible) contentItem.contentY = 0
    Connections {
        target: lobby.page
        function onHostChanged() { lobby.contentItem.contentY = 0 }
    }

    component Panel: Frame {
        Layout.fillWidth: true
        Layout.alignment: Qt.AlignTop
        padding: lobby.availableWidth < 360 ? 14 : 18
        background: Rectangle {
            radius: 20
            color: "#1b2c29"
            border.color: "#304741"
        }
    }

    component QualityButton: MobileButton {
        required property int limit
        visible: lobby.page.host
        compact: true
        leftPadding: 7
        selected: lobby.page.captureLimit === limit
        enabled: !lobby.sharing && !lobby.page.call.choosing && !lobby.page.stoppingShare
        Accessible.description: (selected ? "已选，" : "") + "长边最多 " + limit + " 像素"
        onClicked: lobby.page.captureLimit = limit
    }

    component Heading: Label {
        Layout.fillWidth: true
        font.pixelSize: 21
        font.bold: true
        color: "#eff8f4"
    }

    component Hint: Label {
        Layout.fillWidth: true
        font.pixelSize: 14
        lineHeight: 1.2
        wrapMode: Text.Wrap
        color: "#b2c9c0"
        textFormat: Text.PlainText
    }

    Item {
        width: lobby.availableWidth
        implicitHeight: form.implicitHeight + 36
        ColumnLayout {
            id: form
            y: 18
            width: Math.min(parent.width - 28, lobby.wide ? 860 : 468)
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 14

            RowLayout {
                spacing: 10
                Image {
                    Layout.preferredWidth: 34
                    Layout.preferredHeight: 34
                    source: "qrc:/spectate/ratcast.png"
                    fillMode: Image.PreserveAspectFit
                }
                Label {
                    Layout.fillWidth: true
                    text: "Bazaar Spectate"
                    color: "#f2faf6"
                    font.pixelSize: form.width < 340 ? 17 : 20
                    font.bold: true
                    elide: Text.ElideRight
                }
                MobileButton {
                    objectName: "profileButton"
                    compact: true
                    Layout.maximumWidth: form.width * .36
                    text: page.call.name || "设置昵称"
                    Accessible.name: "修改昵称 " + text
                    enabled: !lobby.busy
                    onClicked: lobby.editName()
                }
            }

            Hint {
                visible: text.length > 0
                color: "#ffe0ad"
                text: page.leaving ? "正在离开房间…" : page.message || page.notice
            }

            GridLayout {
                Layout.fillWidth: true
                columns: lobby.wide ? 2 : 1
                uniformCellWidths: lobby.wide
                columnSpacing: 14
                rowSpacing: 14

                Panel {
                    visible: !page.host
                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 12
                        Heading { text: "加入观战" }
                        TextField {
                            id: codeInput
                            objectName: "roomCodeInput"
                            Layout.fillWidth: true
                            Layout.preferredHeight: 54
                            readonly property string normalized: text.trim().toUpperCase()
                            readonly property bool valid: /^[23456789ABCDEFGHJKLMNPQRSTUVWXYZ]{8}$/.test(normalized)
                            enabled: !lobby.busy
                            placeholderText: "输入 8 位房间码"
                            placeholderTextColor: "#93aaa3"
                            color: "#f3fff8"
                            Accessible.name: "房间码"
                            maximumLength: 32
                            inputMethodHints: Qt.ImhPreferUppercase | Qt.ImhNoPredictiveText
                            horizontalAlignment: TextInput.AlignHCenter
                            font.pixelSize: text.length ? 22 : 16
                            font.capitalization: Font.AllUppercase
                            font.letterSpacing: text.length ? 3 : 0
                            background: Rectangle {
                                radius: 12
                                color: "#101f1d"
                                border.color: codeInput.activeFocus ? "#92e0c5" : "#405953"
                            }
                            onAccepted: if (joinButton.enabled) joinButton.clicked()
                        }
                        Hint {
                            visible: codeInput.normalized.length >= 8 && !codeInput.valid
                            text: "请检查房间码，应为 8 位，不含 0、1、I 和 O。"
                            color: "#ffccb0"
                        }
                        MobileButton {
                            id: joinButton
                            objectName: "joinRoom"
                            Layout.fillWidth: true
                            primary: true
                            text: page.connecting && lobby.joining ? "正在加入…" : "加入房间"
                            enabled: !lobby.busy && codeInput.valid
                            onClicked: lobby.openRoom(codeInput.normalized)
                        }
                    }
                }

                Panel {
                    objectName: "runGameBeforeHosting"
                    visible: !page.host
                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 12
                        Heading { text: "邀请朋友观战" }
                        Hint {
                            text: "先进入《The Bazaar》，再切回这里创建房间。"
                            font.weight: Font.DemiBold
                            color: "#bbead9"
                            Layout.minimumHeight: 54
                            verticalAlignment: Text.AlignVCenter
                        }
                        RowLayout {
                            spacing: 8
                            uniformCellSizes: true
                            MobileButton {
                                Layout.fillWidth: true
                                text: "打开游戏"
                                enabled: !lobby.busy
                                onClicked: page.openGame()
                            }
                            MobileButton {
                                Layout.fillWidth: true
                                text: page.connecting && !lobby.joining ? "创建中…" : "创建房间"
                                selected: true
                                enabled: !lobby.busy
                                onClicked: lobby.openRoom("")
                            }
                        }
                    }
                }

                Panel {
                    visible: page.host
                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 12
                        Heading {
                            text: lobby.sharing ? "正在共享" : page.resumeNeeded ? "等待恢复共享"
                                : page.inRoom ? "房间已创建" : "正在连接房间…"
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                Layout.fillWidth: true
                                text: page.code
                                color: "#9ce4cf"
                                font.pixelSize: 24
                                fontSizeMode: Text.Fit
                                minimumPixelSize: 14
                                font.letterSpacing: 2
                                font.bold: true
                            }
                            MobileButton {
                                compact: true
                                text: "复制房间码"
                                onClicked: {
                                    page.call.copy(page.code)
                                    page.message = "已复制房间码"
                                }
                            }
                        }
                        CheckBox {
                            visible: page.actions.audioAvailable && !lobby.sharing
                            enabled: !page.call.choosing
                            checked: page.gameAudio
                            text: "共享游戏声音（麦克风单独控制）"
                            font.pixelSize: 14
                            palette.windowText: "#d9f2e8"
                            onToggled: page.gameAudio = checked
                        }
                        Hint {
                            text: lobby.sharing ? "切回游戏后继续传送画面。"
                                : page.call.choosing ? "请在系统弹窗中确认共享。"
                                : page.resumeNeeded ? "重新选择游戏画面，朋友可以留在原房间继续观战。"
                                : "把房间码发给朋友。共享时若能选择单个应用，请选《The Bazaar》。"
                        }
                        MobileButton {
                            Layout.fillWidth: true
                            enabled: page.inRoom && !page.call.choosing && !page.stoppingShare
                            primary: true
                            text: lobby.sharing ? "返回游戏" : page.call.choosing ? "等待系统授权…"
                                : page.resumeNeeded ? "恢复共享" : "开始共享"
                            onClicked: lobby.sharing ? page.openGame() : page.beginSharing()
                        }
                        MobileButton {
                            visible: lobby.sharing || !page.call.choosing
                            Layout.fillWidth: true
                            text: lobby.sharing ? "停止共享" : "去游戏"
                            onClicked: lobby.sharing ? page.stopSharing() : page.openGame()
                        }
                        MobileButton {
                            Layout.fillWidth: true
                            destructive: true
                            text: "关闭房间"
                            onClicked: page.leaveRoom("")
                        }
                    }
                }
            }

            MobileButton {
                visible: page.host && !page.overlayAllowed
                Layout.fillWidth: true
                text: "允许游戏内悬浮控件"
                onClicked: page.actions.requestOverlay()
            }

            RowLayout {
                objectName: "hostQualityAndDiagnostics"
                visible: page.host || page.backgroundReportText.length > 0
                Layout.fillWidth: true
                spacing: 4
                QualityButton { text: "标准"; limit: page.standardLimit }
                QualityButton { text: "高清"; limit: page.hdLimit }
                QualityButton { text: "超清"; limit: page.ultraLimit }
                MobileButton {
                    visible: page.host
                    compact: true
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    enabled: page.captureRows.length > 0
                    text: "画面诊断"
                    Accessible.name: "复制画面诊断"
                    onClicked: {
                        const names = {"Size": "输出尺寸", "Encoder": "编码器", "Frame rate": "发送与采集帧率",
                            "Bitrate": "码率", "Encode": "编码耗时", "Skipped, keyframes, dropped": "跳帧、关键帧、丢帧"}
                        page.call.copy("所选长边上限  " + page.captureLimit + "\n" + page.captureRows.filter(row => names[row.label])
                            .map(row => names[row.label] + "  " + row.value).join("\n"))
                        page.message = "已复制画面诊断"
                    }
                }
                MobileButton {
                    compact: true
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    enabled: page.backgroundReportText.length > 0
                    text: page.host ? "后台诊断" : "复制后台诊断"
                    Accessible.name: "复制后台诊断"
                    onClicked: {
                        page.backgroundReportText = page.actions.backgroundReport()
                        page.call.copy(page.backgroundReportText)
                        page.message = "已复制后台诊断"
                    }
                }
            }

            Hint {
                objectName: "ultraHint"
                visible: page.host && page.captureLimit === page.ultraLimit
                text: "超清试用 · 长边最高 2560 像素。若发热或卡顿，请先停止共享，再切回高清。"
                color: "#ffdaa3"
            }

            Button {
                objectName: "checkUpdates"
                visible: page.lobbyAvailable
                Layout.alignment: Qt.AlignHCenter
                flat: true
                implicitHeight: 46
                text: "v" + Qt.application.version + "   ·   检查更新"
                contentItem: Label {
                    text: parent.text
                    color: "#a8c5bb"
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    font.pixelSize: 14
                }
                onClicked: lobby.checkUpdates()
            }
        }
    }

    property bool joining: false
    function openRoom(code) {
        joining = code.length > 0
        Qt.inputMethod.hide()
        codeInput.focus = false
        page.openRoom(code)
    }
}
