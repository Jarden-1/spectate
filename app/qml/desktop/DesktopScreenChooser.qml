import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The screens or the windows to share among, where the desktop has no
// dialog of its own (X11): screens laid out as they stand on the desktop,
// the main one chosen until another is; windows listed by title, the top
// one first and chosen. A double click shares at once. Closed, the share
// is off.
Dialog {
    id: screenChooser

    required property var screens
    signal choiceSubmitted(int index)
    readonly property bool windows: screens.length > 0 && screens[0].window
    property int chosen: 0
    // The desktop the screens make up, and how small it is drawn.
    readonly property real left: screens.length ? Math.min(...screens.map(s => s.x)) : 0
    readonly property real top: screens.length ? Math.min(...screens.map(s => s.y)) : 0
    readonly property real extentWidth: Math.max(1, Math.max(...screens.map(s => s.x + s.width)) - left)
    readonly property real extentHeight: Math.max(1, Math.max(...screens.map(s => s.y + s.height)) - top)

    /// `color` as seen through, at `alpha`.
    function tint(color, alpha) {
        return Qt.rgba(color.r, color.g, color.b, alpha)
    }

    title: windows ? qsTranslate("Main", "Share which window?") : qsTranslate("Main", "Share which screen?")
    modal: true
    anchors.centerIn: Overlay.overlay
    closePolicy: Popup.CloseOnEscape
    onScreensChanged: {
        if (screens.length === 0) {
            close()
            return
        }
        chosen = windows ? 0 : Math.max(0, screens.findIndex(s => s.primary))
        open()
    }
    onAccepted: choiceSubmitted(chosen)
    // Closed any other way (Escape, Cancel): nothing shared. Answered
    // already, the screens are gone and this is not asked.
    onClosed: if (screens.length > 0) choiceSubmitted(-1)

    ColumnLayout {
        width: parent.width

        Item {
            id: desktop

            readonly property real zoom: Math.min(width / screenChooser.extentWidth,
                                                   height / screenChooser.extentHeight)
            Layout.fillWidth: true
            implicitHeight: Math.min(240, width * screenChooser.extentHeight / screenChooser.extentWidth)
            visible: !screenChooser.windows

            Repeater {
                model: screenChooser.screens

                AbstractButton {
                    id: screen

                    required property var modelData
                    required property int index
                    readonly property bool chosen: index === screenChooser.chosen

                    // Centred, a little gap between screens side by side.
                    x: (desktop.width - screenChooser.extentWidth * desktop.zoom) / 2
                       + (modelData.x - screenChooser.left) * desktop.zoom + 3
                    y: (desktop.height - screenChooser.extentHeight * desktop.zoom) / 2
                       + (modelData.y - screenChooser.top) * desktop.zoom + 3
                    width: modelData.width * desktop.zoom - 6
                    height: modelData.height * desktop.zoom - 6
                    focus: chosen
                    hoverEnabled: true
                    Accessible.name: modelData.name
                    onClicked: screenChooser.chosen = index
                    onDoubleClicked: {
                        screenChooser.chosen = index
                        screenChooser.accept()
                    }
                    Keys.onReturnPressed: screenChooser.accept()

                    background: Rectangle {
                        radius: 6
                        color: screen.chosen ? screenChooser.tint(Material.accent, 0.22)
                                             : screenChooser.tint(Material.foreground,
                                                                  screen.hovered ? 0.12 : 0.06)
                        border.width: screen.chosen ? 2 : 1
                        border.color: screen.chosen ? Material.accent
                                                    : screenChooser.tint(Material.foreground, 0.3)
                    }
                    contentItem: ColumnLayout {
                        spacing: 2

                        Item { Layout.fillHeight: true }
                        DesktopGlyph {
                            Layout.alignment: Qt.AlignHCenter
                            glyph: "monitor"
                            color: screen.chosen ? Material.accent : Material.foreground
                            visible: screen.height > 72
                        }
                        Label {
                            Layout.fillWidth: true
                            text: screen.modelData.name
                            textFormat: Text.PlainText
                            horizontalAlignment: Text.AlignHCenter
                            elide: Text.ElideRight
                            font.bold: screen.chosen
                        }
                        Label {
                            Layout.fillWidth: true
                            text: screen.modelData.primary
                                  ? qsTranslate("Main", "%1 × %2, main").arg(screen.modelData.width).arg(screen.modelData.height)
                                  : qsTranslate("Main", "%1 × %2").arg(screen.modelData.width).arg(screen.modelData.height)
                            horizontalAlignment: Text.AlignHCenter
                            elide: Text.ElideRight
                            font.pixelSize: 11
                            opacity: 0.7
                            visible: screen.height > 40
                        }
                        Item { Layout.fillHeight: true }
                    }
                }
            }
        }

        ListView {

            Layout.fillWidth: true
            implicitHeight: Math.min(contentHeight, 320)
            visible: screenChooser.windows
            model: screenChooser.windows ? screenChooser.screens : []
            clip: true
            focus: visible
            currentIndex: screenChooser.chosen
            onCurrentIndexChanged: screenChooser.chosen = currentIndex
            Keys.onReturnPressed: screenChooser.accept()
            ScrollBar.vertical: ScrollBar {}

            delegate: ItemDelegate {
                id: entry

                required property var modelData
                required property int index

                width: ListView.view.width
                highlighted: index === screenChooser.chosen
                Accessible.name: modelData.name
                onClicked: screenChooser.chosen = index
                onDoubleClicked: {
                    screenChooser.chosen = index
                    screenChooser.accept()
                }

                // Chosen as a screen is: in the accent, apart from where
                // the mouse is.
                background: Rectangle {
                    radius: 6
                    color: entry.highlighted ? screenChooser.tint(Material.accent, 0.22)
                         : entry.hovered ? screenChooser.tint(Material.foreground, 0.08)
                         : "transparent"
                    border.width: entry.highlighted ? 2 : 0
                    border.color: Material.accent
                }
                contentItem: RowLayout {
                    spacing: 12

                    DesktopGlyph {
                        glyph: "app-window"
                        color: entry.highlighted ? Material.accent : Material.foreground
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0

                        Label {
                            Layout.fillWidth: true
                            text: entry.modelData.name.length > 0 ? entry.modelData.name
                                                                    : entry.modelData.program
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            font.bold: entry.highlighted
                        }
                        Label {
                            Layout.fillWidth: true
                            text: entry.modelData.program.length > 0
                                  ? qsTranslate("Main", "%1, %2 × %3").arg(entry.modelData.program)
                                        .arg(entry.modelData.width).arg(entry.modelData.height)
                                  : qsTranslate("Main", "%1 × %2").arg(entry.modelData.width).arg(entry.modelData.height)
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            font.pixelSize: 11
                            opacity: 0.7
                        }
                    }
                }
            }
        }
    }
    footer: DialogButtonBox {
        Button {
            text: qsTranslate("Main", "Share")
            icon.source: "../icons/screen-share.svg"
            highlighted: true
            DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
        }
        Button {
            text: qsTranslate("Main", "Cancel")
            flat: true
            DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
        }
    }
}
