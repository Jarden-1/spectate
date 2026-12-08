import QtQuick
import QtQuick.Controls

/// A menu as wide as its widest item shown, within the window: Material's
/// is of a fixed width, eliding the longer ones (a phone's Russian).
Menu {
    required property real windowWidth
    width: {
        let widest = implicitWidth
        for (let i = 0; i < count; ++i) {
            const item = itemAt(i)
            if (item && item.visible)
                widest = Math.max(widest, item.implicitWidth + leftPadding + rightPadding)
        }
        return Math.min(widest, windowWidth - 16)
    }
}
