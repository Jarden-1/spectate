import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: stats

    required property var readings
    required property bool showLogFolder
    required property var qualityColor
    signal logFolderRequested()
    property bool shown: false

    implicitHeight: statsColumn.implicitHeight + 24
    color: "#e6111214"
    radius: 6
    border.color: "#4e5058"

    ScrollView {
        anchors.fill: parent
        anchors.margins: 12
        contentWidth: availableWidth
        clip: true

        ColumnLayout {
            id: statsColumn
            width: parent.width
            spacing: 10

            Label {
                text: qsTranslate("Main", "Measuring…")
                opacity: 0.7
                visible: stats.readings.length === 0
            }

            Repeater {
                model: stats.readings

                ColumnLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 2

                    RowLayout {
                        spacing: 6
                        DesktopStatusDot {
                            color: stats.qualityColor(modelData.quality)
                        }
                        Label {
                            text: modelData.title
                            font.bold: true
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        text: modelData.reason
                        wrapMode: Text.Wrap
                        color: stats.qualityColor(modelData.quality)
                        visible: text.length > 0
                    }
                    Repeater {
                        model: modelData.rows

                        RowLayout {
                            required property var modelData
                            Layout.fillWidth: true
                            spacing: 12

                            Label {
                                Layout.preferredWidth: 140
                                text: modelData.label
                                opacity: 0.7
                                font.pixelSize: 12
                            }
                            Label {
                                Layout.fillWidth: true
                                text: modelData.value
                                font.family: "monospace"
                                font.pixelSize: 12
                                wrapMode: Text.Wrap
                            }
                        }
                    }
                }
            }

            Button {
                text: qsTranslate("Main", "Open log folder")
                icon.source: "../icons/folder-open.svg"
                flat: true
                visible: stats.showLogFolder
                onClicked: stats.logFolderRequested()
            }
        }
    }
}
