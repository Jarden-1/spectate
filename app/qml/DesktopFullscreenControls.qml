import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Ratcast.Call

// Whose share along the top, the controls along the bottom: there while
// the mouse moves or is over the controls, gone with the cursor after a
// moment still.
Item {
    id: chrome
    required property CallController controller
    required property bool fullScreen
    required property bool cameraFullScreen
    required property string fullScreenCamera
    required property string fullScreenName
    required property color windowColor
    required property var qualityColor
    signal returnRequested()

    component CallButton: DesktopCallButton { statusBorder: chrome.windowColor }

    property bool awake: true
    readonly property bool shown: awake || controlsHover.hovered

    function wake() {
        awake = true
        stillTimer.restart()
    }

    visible: chrome.fullScreen && opacity > 0
    opacity: shown ? 1 : 0
    Behavior on opacity {
        NumberAnimation {
            duration: 250
        }
    }

    Timer {
        id: stillTimer
        interval: 2500
        onTriggered: chrome.awake = false
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: 64
        gradient: Gradient {
            GradientStop {
                position: 0
                color: "#cc000000"
            }
            GradientStop {
                position: 1
                color: "transparent"
            }
        }

        DesktopPlainLabel {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 16
            font.pixelSize: 16
            text: chrome.fullScreenCamera === "self" ? qsTranslate("Main", "Your camera")
                : chrome.cameraFullScreen ? qsTranslate("Main", "%1's camera").arg(chrome.fullScreenName)
                : qsTranslate("Main", "%1's share").arg(chrome.fullScreenName)
        }
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 96
        gradient: Gradient {
            GradientStop {
                position: 0
                color: "transparent"
            }
            GradientStop {
                position: 1
                color: "#cc000000"
            }
        }

        // Round, their names on hovering, as the room's: one row on a phone
        // held either way, the sound's slider giving way.
        RowLayout {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 16
            width: Math.min(implicitWidth, parent.width - 32)
            spacing: 6

            HoverHandler {
                id: controlsHover
                // A touch is no pointer kept over them: they hide.
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            }

            CallButton {
                text: chrome.controller.muted ? qsTranslate("Main", "Unmute") : qsTranslate("Main", "Mute")
                tip: chrome.controller.muted ? qsTranslate("Main", "Unmute: the others hear you again")
                                : qsTranslate("Main", "Mute: the others do not hear you")
                iconName: chrome.controller.muted ? "mic-off" : "mic"
                alarm: chrome.controller.muted
                onClicked: chrome.controller.muted = !chrome.controller.muted
            }
            CallButton {
                text: chrome.controller.deafened ? qsTranslate("Main", "Undeafen") : qsTranslate("Main", "Deafen")
                tip: chrome.controller.deafened ? qsTranslate("Main", "Undeafen: hear the others, and be heard")
                                   : qsTranslate("Main", "Deafen: you hear nobody, and nobody hears you")
                iconName: chrome.controller.deafened ? "headphone-off" : "headphones"
                alarm: chrome.controller.deafened
                onClicked: chrome.controller.deafened = !chrome.controller.deafened
            }
            DesktopStatusDot {
                Layout.leftMargin: 4
                Layout.rightMargin: 4
                color: chrome.qualityColor(chrome.controller.quality)

                HoverHandler {
                    id: fullQualityHover
                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                }
                ToolTip.visible: fullQualityHover.hovered && chrome.controller.quality.length > 0
                ToolTip.text: chrome.controller.qualityReason.length > 0
                              ? chrome.controller.quality + ": " + chrome.controller.qualityReason : chrome.controller.quality
            }
            // A share's; a camera has none.
            DesktopShareVolume {
                controller: chrome.controller
                Layout.fillWidth: true
                Layout.maximumWidth: implicitWidth
                visible: !chrome.cameraFullScreen
            }
            CallButton {
                visible: !chrome.cameraFullScreen
                text: qsTranslate("Main", "Stop watching")
                iconName: "eye-off"
                onClicked: {
                    chrome.returnRequested()
                    chrome.controller.watch("")
                }
            }
            CallButton {
                text: qsTranslate("Main", "Leave full screen")
                tip: text + "\n" + qsTranslate("Main", "Esc, F, or a double click")
                iconName: "minimize"
                highlighted: true
                onClicked: chrome.returnRequested()
            }
        }
    }
}
