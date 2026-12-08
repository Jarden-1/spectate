import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Ratcast.Call

/// How loud the share watched plays, beside the voices.
RowLayout {
    id: volume
    required property CallController controller
    spacing: 4

    Label {
        text: qsTranslate("Main", "Sound")
    }
    Slider {
        id: slider
        Layout.fillWidth: true
        Layout.preferredWidth: 140
        from: 0
        to: volume.controller.maxVolume
        stepSize: 0.05
        value: volume.controller.shareVolume
        onMoved: volume.controller.shareVolume = value
    }
    Label {
        Layout.preferredWidth: 40
        text: qsTranslate("Main", "%1%").arg(Math.round(slider.value * 100))
    }
}
