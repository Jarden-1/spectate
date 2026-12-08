import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Ratcast.Call
import Ratcast.Video

// The share watched, and the cameras: beside it, or alone in the middle;
// full screen, the share alone on the whole of it. Narrow, across the top:
// the share as wide as it is, its buttons and the cameras under it.
Item {
    id: stage
    required property CallController controller
    required property real controlsTop
    required property bool compact
    required property bool mobile
    required property bool watching
    required property bool fullScreen
    required property bool cameraFullScreen
    required property string fullScreenCamera
    required property int cameraTiles
    required property string notice
    required property bool chromeShown
    required property int ownShareCorner
    required property bool ownShareShown
    required property bool ownShareLive
    required property var memberName

    readonly property alias video: picture
    readonly property alias localCamera: ownCamera
    readonly property alias fullCameraWide: fullCamera.pictureWide
    readonly property VideoView sharePreview: ownShare.visible && ownShareShown && ownShareLive
        ? ownShareView : null

    signal fullScreenRequested(bool enabled)
    signal cameraFullScreenRequested(string id, string name)
    signal cameraGone(string id)
    signal chromeWakeRequested()
    signal ownShareCornerRequested(int corner)
    signal ownShareVisibilityRequested(bool shown)
    readonly property bool camerasBeside: stage.watching && stage.cameraTiles > 0
                                          && !stage.fullScreen && !stage.compact
    /// Narrow, the top of one column.
    readonly property bool column: stage.compact && !stage.fullScreen
    // Bound, not anchored at the bottom: see the members' pane.
    height: stage.fullScreen ? parent.height
          : !stage.column ? stage.controlsTop - 24
          : stage.watching ? cameras.y + (cameras.visible ? cameras.height : 0)
          : Math.max(120, (stage.controlsTop - 24) * 0.45)

    VideoView {
        id: picture
        anchors.left: parent.left
        anchors.top: parent.top
        height: stage.column ? stage.width * 9 / 16 : stage.height
        anchors.right: stage.camerasBeside ? cameras.left : parent.right
        anchors.rightMargin: stage.camerasBeside ? 12 : 0
        visible: stage.watching && !stage.cameraFullScreen
    }

    // A double click on the share takes it full screen and back; full
    // screen, the mouse moving brings the controls and the cursor.
    MouseArea {
        anchors.fill: picture
        enabled: stage.watching
        hoverEnabled: stage.fullScreen
        cursorShape: stage.fullScreen && !stage.chromeShown ? Qt.BlankCursor : Qt.ArrowCursor
        onDoubleClicked: stage.fullScreenRequested(!stage.fullScreen)
        // A touch brings them as the mouse does.
        onPressed: if (stage.fullScreen) stage.chromeWakeRequested()
        onPositionChanged: if (stage.fullScreen) stage.chromeWakeRequested()
    }

    // A camera full screen: its tile's view moved here (Tile's `place`),
    // and back as it ends.
    Item {
        id: fullCamera

        /// The view in it wider than high (or none yet: as a share).
        readonly property bool pictureWide: children.length === 0
            || children[0].pictureSize.width >= children[0].pictureSize.height

        anchors.fill: parent
        visible: stage.cameraFullScreen
    }
    MouseArea {
        anchors.fill: fullCamera
        enabled: stage.cameraFullScreen
        hoverEnabled: true
        cursorShape: stage.chromeShown ? Qt.ArrowCursor : Qt.BlankCursor
        onDoubleClicked: stage.fullScreenRequested(false)
        onPressed: stage.chromeWakeRequested()
        onPositionChanged: stage.chromeWakeRequested()
    }

    // Under the buttons over the share, to read them by whatever it shows.
    Rectangle {
        anchors.fill: shareRow
        anchors.margins: -4
        radius: 12
        color: "#99000000"
        visible: shareRow.visible && !stage.column
    }

    // Over the share; narrow, under it. On a phone or narrow, the buttons
    // their icons alone (their names on hovering), the sound beside them:
    // their names do not fit.
    RowLayout {
        id: shareRow
        readonly property bool iconsOnly: stage.mobile || stage.column
        anchors.top: stage.column ? picture.bottom : parent.top
        anchors.topMargin: stage.column ? 8 : 0
        anchors.horizontalCenter: picture.horizontalCenter
        width: stage.column ? stage.width : Math.min(implicitWidth, picture.width)
        visible: stage.watching && !stage.fullScreen

        Button {
            text: qsTranslate("Main", "Stop watching")
            icon.source: "../icons/eye-off.svg"
            display: shareRow.iconsOnly ? AbstractButton.IconOnly : AbstractButton.TextBesideIcon
            onClicked: stage.controller.watch("")
            ToolTip.visible: hovered && shareRow.iconsOnly
            ToolTip.text: text
        }
        Button {
            text: qsTranslate("Main", "Full screen")
            icon.source: "../icons/maximize.svg"
            display: shareRow.iconsOnly ? AbstractButton.IconOnly : AbstractButton.TextBesideIcon
            onClicked: stage.fullScreenRequested(true)
            ToolTip.visible: hovered
            ToolTip.text: shareRow.iconsOnly
                          ? text + "\n" + qsTranslate("Main", "F, or a double click on the share; Esc to leave")
                          : qsTranslate("Main", "F, or a double click on the share; Esc to leave")
        }
        DesktopShareVolume {
            controller: stage.controller
            Layout.fillWidth: shareRow.iconsOnly
            Layout.leftMargin: 8
        }
    }

    Label {
        anchors.top: parent.top
        anchors.topMargin: 56
        anchors.horizontalCenter: parent.horizontalCenter
        z: 1  // over the cameras
        padding: 8
        text: stage.notice
        textFormat: Text.PlainText
        visible: text.length > 0 && !stage.watching
        background: Rectangle {
            color: "#e6111214"
            radius: 6
        }
    }

    Label {
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 420)
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        opacity: 0.6
        text: qsTranslate("Main", "Everyone here hears everyone. Share a screen or turn a camera on, " +
                   "and the others see it.")
        visible: !stage.watching && memberTiles.count === 0 && !stage.controller.camera && !stage.controller.sharing
    }

    // A member's place on the stage: its camera, or its name until there
    // is one to show; ringed while it speaks.
    component Tile: Rectangle {
        id: tile
        default property alias content: holder.data
        /// Where its view is, but full screen.
        readonly property Item place: holder
        /// Whose camera it shows, as setCameraFullScreen() takes it.
        property string cameraId
        property string caption
        /// Whose first letter stands for the pictures not shown.
        property string named: caption
        /// Its member speaking.
        property bool ringed
        /// Its pictures shown.
        property bool showing
        /// A word in its corner.
        property string note
        color: "#111214"
        radius: 6
        border.color: ringed ? Material.color(Material.Green) : "#4e5058"
        border.width: ringed ? 3 : 1
        clip: true

        Rectangle {
            anchors.centerIn: parent
            width: Math.min(parent.width, parent.height) * 0.4
            height: width
            radius: width / 2
            color: "#2b2d31"
            visible: !tile.showing

            Label {
                anchors.centerIn: parent
                text: tile.named.length > 0 ? tile.named[0].toUpperCase() : "?"
                textFormat: Text.PlainText
                font.pixelSize: parent.width * 0.45
            }
        }
        Item {
            id: holder
            anchors.fill: parent
            anchors.margins: 3
            visible: tile.showing
        }
        HoverHandler {
            id: tileHover
        }
        // A double click or tap on the camera takes it full screen.
        TapHandler {
            enabled: tile.showing
            onDoubleTapped: stage.cameraFullScreenRequested(tile.cameraId, tile.named)
        }
        // The same, for whoever does not know to: on hovering, and
        // always on a phone.
        Rectangle {
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 6
            width: 28
            height: 28
            radius: 14
            color: maximizeHover.hovered ? "#cc000000" : "#99000000"
            visible: tile.showing && (tileHover.hovered || stage.mobile)

            DesktopGlyph {
                anchors.centerIn: parent
                glyph: "maximize"
                color: "white"
                opacity: 1
            }
            HoverHandler {
                id: maximizeHover
                cursorShape: Qt.PointingHandCursor
                // A touch hovers nothing: no tip or highlight left behind.
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            }
            TapHandler {
                onTapped: stage.cameraFullScreenRequested(tile.cameraId, tile.named)
            }
            ToolTip.visible: maximizeHover.hovered
            ToolTip.text: qsTranslate("Main", "Full screen")
        }
        Label {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: 6
            text: tile.caption
            textFormat: Text.PlainText
            elide: Text.ElideRight
            font.pixelSize: 11
            style: Text.Outline
            styleColor: "#000000"
        }
        Label {
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 6
            text: tile.note
            visible: text.length > 0
            opacity: 0.7
            font.pixelSize: 11
        }
    }

    // Beside the share a column of the cameras shown; without one, a grid
    // of everyone, each as large as the stage lets them all be.
    Flow {
        id: cameras

        readonly property int tiles: memberTiles.count + 1
        /// The grid's columns: those that make the tiles largest.
        readonly property int columns: {
            let best = 1
            let widest = 0
            for (let c = 1; c <= tiles; ++c) {
                const rows = Math.ceil(tiles / c)
                const across = (stage.width - (c - 1) * spacing) / c
                const down = (stage.height - (rows - 1) * spacing) / rows * 4 / 3
                if (Math.min(across, down) > widest) {
                    widest = Math.min(across, down)
                    best = c
                }
            }
            return best
        }
        readonly property real tileWidth: stage.watching
            ? (stage.column ? 120 : Math.min(240, stage.width * 0.3))
            : Math.min((stage.width - (columns - 1) * spacing) / columns,
                       (stage.height - (Math.ceil(tiles / columns) - 1) * spacing)
                       / Math.ceil(tiles / columns) * 4 / 3)

        // Placed, not anchored: anchors swapped by bindings meet for a
        // moment (right and horizontalCenter), which stretches the column
        // over the whole stage and leaves the share no room.
        x: !stage.watching ? (stage.width - width) / 2 : stage.column ? 0 : stage.width - width
        y: !stage.watching ? (stage.height - height) / 2
         : stage.column ? shareRow.y + shareRow.height + 8 : 0
        width: !stage.watching ? columns * tileWidth + (columns - 1) * spacing
             : stage.column ? stage.width : tileWidth
        spacing: 8
        visible: !stage.fullScreen && (stage.watching ? stage.cameraTiles > 0
                                                    : memberTiles.count > 0 || stage.controller.camera)

        // A tile a member: the view stays as long as the member does.
        Repeater {
            id: memberTiles
            model: stage.controller.members

            Tile {
                id: tile
                required property string peerId
                required property string peer
                required property string name
                required property bool camera
                required property bool cameraShown
                required property bool speaking
                width: cameras.tileWidth
                height: width * 3 / 4
                visible: !stage.watching || cameraShown
                caption: stage.memberName(name, peer)
                cameraId: peerId
                ringed: tile.speaking
                showing: cameraShown
                // On, but not among the last to speak.
                note: camera && !cameraShown ? qsTranslate("Main", "camera hidden") : ""
                onShowingChanged: if (!showing) stage.cameraGone(peerId)

                VideoView {
                    id: theirCamera
                    parent: stage.fullScreenCamera === tile.peerId ? fullCamera : tile.place
                    anchors.fill: parent
                }
                Component.onCompleted: stage.controller.setCameraView(tile.peerId, theirCamera)
                Component.onDestruction: {
                    stage.cameraGone(tile.peerId)
                    stage.controller.setCameraView(tile.peerId, null)
                }
            }
        }

        Tile {
            width: cameras.tileWidth
            height: width * 3 / 4
            visible: !stage.watching || stage.controller.camera
            id: ownTile
            caption: qsTranslate("Main", "You")
            named: stage.controller.name
            cameraId: "self"
            ringed: stage.controller.speaking
            showing: stage.controller.camera
            onShowingChanged: if (!showing) stage.cameraGone("self")

            // As a mirror shows one: what is left of the user is on the
            // left. A phone's back camera as it sees, as the others do.
            VideoView {
                id: ownCamera
                parent: stage.fullScreenCamera === "self" ? fullCamera : ownTile.place
                anchors.fill: parent
                transform: Scale {
                    origin.x: ownCamera.width / 2
                    xScale: stage.controller.cameraMirrored ? -1 : 1
                }
            }
        }
    }

    // What this side shares, as the others see it: small, in a corner of
    // the stage, dragged to another; hidden on asking, a button in its
    // place. Not on a phone: it shares the screen it would be shown on.
    Rectangle {
        id: ownShare

        readonly property real margin: 8
        /// The most it takes of the stage either way; its shape the
        /// picture's, a window's upright one too.
        readonly property real across: Math.min(stage.compact ? 200 : 320, stage.width * 0.4)
        readonly property real down: Math.min(across, stage.height * 0.5)
        readonly property size shownSize: ownShareView.pictureSize
        /// The picture's scale into that; 0 before the first.
        readonly property real fit: shownSize.width > 0
            ? Math.min(across / shownSize.width, down / shownSize.height) : 0

        /// Back to its corner, bound to it again: after a drag.
        function place() {
            ownShare.x = Qt.binding(() => (stage.ownShareCorner & 1)
                                          ? stage.width - ownShare.width - ownShare.margin
                                          : ownShare.margin)
            ownShare.y = Qt.binding(() => (stage.ownShareCorner & 2)
                                          ? stage.height - ownShare.height - ownShare.margin
                                          : ownShare.margin)
        }

        Component.onCompleted: place()
        z: 2  // over the share and the cameras
        visible: stage.controller.sharing && !stage.fullScreen && !stage.mobile
        // The picture's border round it.
        width: !stage.ownShareShown ? showOwnShare.implicitWidth
             : fit > 0 ? shownSize.width * fit + 2 : across
        height: !stage.ownShareShown ? showOwnShare.implicitHeight
              : fit > 0 ? shownSize.height * fit + 2 : across * 9 / 16
        color: stage.ownShareShown ? "#111214" : "transparent"
        radius: 6
        border.color: !stage.ownShareShown ? "transparent"
                    : stage.ownShareLive ? "#4e5058" : "#2fd573"
        clip: true

        VideoView {
            id: ownShareView
            anchors.fill: parent
            anchors.margins: 1
            visible: stage.ownShareShown
        }
        // A share ended: no picture of it left for the next.
        Connections {
            target: call
            function onSharingChanged() {
                if (!stage.controller.sharing)
                    ownShareView.clear()
            }
        }
        // Only this picture rests: the share goes on, and it says so, so
        // that nobody takes it for over. Still, on purpose: anything
        // moving here would have the window drawn over a game.
        Rectangle {
            anchors.fill: parent
            anchors.margins: 1
            radius: 5
            color: "#b4111214"
            opacity: stage.ownShareShown && !stage.ownShareLive ? 1 : 0
            visible: opacity > 0
            Behavior on opacity {
                NumberAnimation {
                    duration: 180
                }
            }

            ColumnLayout {
                id: ownShareResting
                anchors.centerIn: parent
                width: parent.width - 24
                spacing: 4

                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    spacing: 8

                    Rectangle {
                        implicitWidth: 10
                        implicitHeight: 10
                        radius: width / 2
                        color: "#2fd573"

                        Rectangle {
                            anchors.fill: parent
                            anchors.margins: -4
                            radius: width / 2
                            color: "transparent"
                            border.width: 2
                            border.color: "#2fd573"
                            opacity: 0.35
                        }
                    }
                    Label {
                        // The dot and its gap beside it.
                        Layout.maximumWidth: ownShareResting.width - 18
                        text: qsTranslate("Main", "Still sharing")
                        font.bold: true
                        font.pixelSize: 14
                        wrapMode: Text.Wrap
                    }
                }
                Label {
                    Layout.fillWidth: true
                    // No room for it under a picture this low.
                    visible: ownShare.height >= 90
                    text: qsTranslate("Main", "Only this preview is paused. The others still see your share.")
                    font.pixelSize: 11
                    opacity: 0.9
                    wrapMode: Text.Wrap
                    horizontalAlignment: Text.AlignHCenter
                }
            }
        }
        Label {
            anchors.left: parent.left
            anchors.bottom: parent.bottom
            anchors.margins: 6
            text: qsTranslate("Main", "Your share")
            visible: stage.ownShareShown && stage.ownShareLive
            font.pixelSize: 11
            style: Text.Outline
            styleColor: "#000000"
        }
        // Dark under it, to be seen over any picture.
        ToolButton {
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 4
            width: 26
            height: 26
            visible: stage.ownShareShown
            display: AbstractButton.IconOnly
            icon.source: "../icons/eye-off.svg"
            icon.width: 14
            icon.height: 14
            padding: 0
            background: Rectangle {
                radius: width / 2
                color: parent.hovered ? "#e6111214" : "#99111214"
            }
            onClicked: stage.ownShareVisibilityRequested(false)
            ToolTip.visible: hovered
            ToolTip.text: qsTranslate("Main", "Hide your share")
        }
        Button {
            id: showOwnShare
            visible: !stage.ownShareShown
            text: qsTranslate("Main", "Your share")
            icon.source: "../icons/eye.svg"
            onClicked: stage.ownShareVisibilityRequested(true)
            ToolTip.visible: hovered
            ToolTip.text: qsTranslate("Main", "See what the others see")
        }

        DragHandler {
            target: ownShare
            enabled: stage.ownShareShown
            // Let go: into the corner nearest.
            onActiveChanged: {
                if (active)
                    return
                const right = ownShare.x + ownShare.width / 2 > stage.width / 2
                const bottom = ownShare.y + ownShare.height / 2 > stage.height / 2
                stage.ownShareCornerRequested((right ? 1 : 0) | (bottom ? 2 : 0))
                ownShare.place()
            }
        }
        HoverHandler {
            id: ownShareHover
            enabled: stage.ownShareShown
        }
        ToolTip.visible: ownShareHover.hovered && stage.ownShareShown
        ToolTip.delay: 800
        ToolTip.text: settingsDialog.keepSharePreview
                      ? qsTranslate("Main", "What the others see. Drag it to another corner.")
                      : qsTranslate("Main", "What the others see. It pauses here while you are in another " +
                             "window; your share goes on. Drag it to another corner.")
    }
}

// How the call goes: a section a part, each with its quality and what was
// measured.
