import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes

Item {
    id: overlay
    required property rect videoRect
    required property var marks
    required property var frameNow
    required property bool drawing
    property bool canInspect: false
    property bool canInspectMonster: false
    property bool showViewerPointer: false
    property bool inspectEnchants: false
    property string enchantShortcutLabel: "Ctrl"
    property var cardArt: ({})
    signal requestBoardArt(var ids)
    property point cursor: Qt.point(-1, -1)
    readonly property bool showingPicture: videoRect.width > 0 && videoRect.height > 0
    readonly property point pointed: normalized(cursor.x, cursor.y)
    property var inspectedCard: null
    property point lastCursor: Qt.point(-1, -1)
    property double movedAt: 0
    property var points: []
    property var localTrail: []
    readonly property bool hasLocalTrail: localTrail.length > 1
    property bool dragging: false
    property bool moved: false
    property double stroke: 0
    readonly property color laserColor: "#ff233d"

    function normalized(x, y) {
        return showingPicture ? Qt.point((x - videoRect.x) / videoRect.width,
            (y - videoRect.y) / videoRect.height) : Qt.point(-1, -1)
    }

    function inside(point) {
        return point.x >= 0 && point.x <= 1 && point.y >= 0 && point.y <= 1
    }

    function addPoint(x, y) {
        const point = normalized(x, y)
        if (!inside(point)) {
            flushTrail()
            points = []
            localTrail = []
            return
        }
        const previous = localTrail[localTrail.length - 1]
        if (previous && Math.hypot((point.x - previous[0]) * videoRect.width,
                (point.y - previous[1]) * videoRect.height) < 2) return
        const next = [point.x, point.y]
        localTrail = localTrail.concat([next]).slice(-96)
        points = points.length < 12 ? points.concat([next]) : points.slice(0, -1).concat([next])
    }

    function flushTrail() {
        if (points.length > 1 && marks.sendMark("trail", frameNow(), points, stroke))
            points = [points[points.length - 1]]
    }

    function finishTrail() {
        if (!dragging) return
        dragging = false
        if (moved) {
            flushTrail()
            if (points.length > 1) relayTrail.restart()
        } else if (points.length) {
            marks.sendMark("point", frameNow(), points, stroke)
            points = []
        }
        fadeTrail.restart()
    }

    onDrawingChanged: if (!drawing) {
        finishTrail()
    } else {
        inspectedCard = null
        monsterBoard.close()
    }
    Timer {
        id: relayTrail
        interval: 80
        onTriggered: {
            overlay.flushTrail()
            if (!overlay.dragging) overlay.points = []
        }
    }
    Timer { id: fadeTrail; interval: 720; onTriggered: localInk.opacity = 0 }
    onCanInspectChanged: if (!canInspect) inspectedCard = null
    onCanInspectMonsterChanged: if (!canInspectMonster) monsterBoard.close()
    onCursorChanged: {
        if (Math.hypot(cursor.x - lastCursor.x, cursor.y - lastCursor.y) >= 3) {
            lastCursor = cursor
            movedAt = Date.now()
            const hovered = normalized(cursor.x, cursor.y)
            if (inspectedCard && marks.cardAt(hovered, frameNow())?.id !== inspectedCard.id)
                inspectedCard = null
        }
    }
    Timer {
        interval: 75
        repeat: true
        running: overlay.canInspect && !overlay.drawing && overlay.inside(overlay.pointed)
        onTriggered: {
            if (Date.now() - overlay.movedAt < 230) return
            overlay.inspectedCard = overlay.marks.cardAt(overlay.pointed, overlay.frameNow())
        }
        onRunningChanged: if (!running) overlay.inspectedCard = null
    }

    Item {
        x: overlay.videoRect.x
        y: overlay.videoRect.y
        width: overlay.videoRect.width
        height: overlay.videoRect.height
        clip: true
        LaserTrace {
            id: localInk
            anchors.fill: parent
            points: overlay.localTrail
            ink: overlay.laserColor
            onOpacityChanged: if (opacity === 0) overlay.localTrail = []
            Behavior on opacity {
                enabled: !overlay.dragging
                NumberAnimation { duration: 340; easing.type: Easing.OutQuad }
            }
        }
        Repeater {
            model: overlay.marks.visibleMarks
            delegate: Item {
                id: event
                required property var modelData
                readonly property var points: modelData.points
                readonly property color ink: modelData.local ? overlay.laserColor
                    : overlay.marks?.colors[modelData.color] || overlay.laserColor
                readonly property bool dot: modelData.kind === "point"
                readonly property var tip: points[points.length - 1]
                anchors.fill: parent
                opacity: Math.max(0, Math.min(1, (modelData.until - (overlay.marks?.now || modelData.until)) / (dot ? 400 : 340)))
                Rectangle {
                    visible: event.dot
                    x: event.tip[0] * event.width - width / 2
                    y: event.tip[1] * event.height - height / 2
                    width: 28
                    height: width
                    radius: width / 2
                    color: "transparent"
                    border.width: 2
                    border.color: event.ink
                }
                LaserTrace {
                    anchors.fill: parent
                    points: event.dot ? [] : event.points
                    ink: event.ink
                }
                Label {
                    visible: event.modelData.label.length > 0
                    x: Math.max(0, Math.min(event.width - width, event.tip[0] * event.width + 17))
                    y: Math.max(0, event.tip[1] * event.height - height - 8)
                    text: event.modelData.label
                    textFormat: Text.PlainText
                    color: event.ink
                    font.bold: true
                    padding: 4
                    background: Rectangle { radius: 4; color: "#db21160f" }
                }
            }
        }
    }

    component LaserTrace: Shape {
        id: trace
        required property var points
        required property color ink
        readonly property string route: points.length > 1
            ? "M " + points.map(p => `${(p[0] * width).toFixed(1)},${(p[1] * height).toFixed(1)}`).join(" L ") : ""
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeWidth: 11
            strokeColor: Qt.alpha(trace.ink, .16)
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathSvg { path: trace.route }
        }
        ShapePath {
            strokeWidth: 5.5
            strokeColor: Qt.alpha(trace.ink, .72)
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathSvg { path: trace.route }
        }
        ShapePath {
            strokeWidth: 1.8
            strokeColor: Qt.tint(trace.ink, "#70ffffff")
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathSvg { path: trace.route }
        }
    }

    Item {
        x: overlay.videoRect.x
        y: overlay.videoRect.y
        width: overlay.videoRect.width
        height: overlay.videoRect.height
        clip: true
        visible: overlay.drawing && pointer.containsMouse
        Rectangle {
            x: pointer.mouseX - width / 2
            y: pointer.mouseY - height / 2
            width: 21
            height: width
            radius: width / 2
            color: Qt.alpha(overlay.laserColor, .25)
            border.color: overlay.laserColor
            Rectangle {
                anchors.centerIn: parent
                width: 7
                height: width
                radius: width / 2
                color: "#fff0f2"
                border.color: overlay.laserColor
            }
        }
    }

    MouseArea {
        id: pointer
        x: overlay.videoRect.x
        y: overlay.videoRect.y
        width: overlay.videoRect.width
        height: overlay.videoRect.height
        enabled: overlay.drawing
        hoverEnabled: enabled
        preventStealing: true
        acceptedButtons: Qt.AllButtons
        cursorShape: Qt.BlankCursor
        onPressed: mouse => {
            if (mouse.button !== Qt.LeftButton) return
            overlay.dragging = true
            relayTrail.stop()
            fadeTrail.stop()
            localInk.opacity = 1
            overlay.localTrail = []
            overlay.points = []
            overlay.stroke = Date.now()
            overlay.moved = false
            overlay.addPoint(x + mouse.x, y + mouse.y)
        }
        onPositionChanged: mouse => {
            if (!overlay.dragging) return
            overlay.addPoint(x + mouse.x, y + mouse.y)
            if (overlay.hasLocalTrail) {
                overlay.moved = true
                if (!relayTrail.running) {
                    overlay.flushTrail()
                    relayTrail.start()
                }
            }
        }
        onReleased: mouse => {
            if (mouse.button !== Qt.LeftButton || !overlay.dragging) return
            overlay.addPoint(x + mouse.x, y + mouse.y)
            overlay.moved = overlay.moved || overlay.hasLocalTrail
            overlay.finishTrail()
        }
        onCanceled: overlay.finishTrail()
        onWheel: wheel => wheel.accepted = true
    }

    WheelHandler {
        enabled: cardNote.visible && cardNote.scrollLimit > 0
        onWheel: event => cardNote.scrollOffset = Math.min(cardNote.scrollLimit,
            Math.max(0, cardNote.scrollOffset - event.angleDelta.y / 2))
    }

    TapHandler {
        acceptedButtons: Qt.RightButton
        enabled: overlay.canInspectMonster && !overlay.drawing
        onTapped: eventPoint => {
            const point = overlay.normalized(eventPoint.position.x, eventPoint.position.y)
            const encounter = overlay.inside(point) ? overlay.marks.cardAt(point, overlay.frameNow()) : null
            if (encounter?.kind !== "monster") return
            monsterBoard.encounter = encounter
            overlay.requestBoardArt([encounter.artId].concat(monsterBoard.lineup.map(entry => entry?.artId)))
            monsterBoard.open()
        }
    }

    Popup {
        id: monsterBoard
        objectName: "spectateMonsterBoard"
        property var encounter: null
        readonly property var lineup: Array.isArray(encounter?.lineup) ? encounter.lineup.slice(0, 20) : []
        readonly property var items: lineup.filter(entry => entry && !entry.skill)
        readonly property var skills: lineup.filter(entry => entry?.skill)
        readonly property int slots: items.reduce((sum, item) => sum + cardSpan(item), 0)
        readonly property var tierColors: ["#db9467", "#c6d2e7", "#ffe079", "#95e8fa", "#ff9e62"]
        readonly property var rewards: [
            { label: "金币", value: Number(encounter?.gold || 0), icon: overlay.cardArt["stat-coins"] ? "stat-coins" : "coins" },
            { label: "经验", value: Number(encounter?.experience || 0), icon: "xp" }
        ].filter(reward => reward.value > 0)
        property var selected: null
        property Item hoveredTile: null
        property Item focusedTile: null
        readonly property Item inspectedTile: hoveredTile || focusedTile
        function cardSpan(item) { return Math.max(1, Math.min(3, Number(item?.span) || 1)) }
        function portrait(id) {
            return typeof id === "string" && /^[a-f0-9]{32}$/.test(id) ? overlay.cardArt["card/" + id] || "" : ""
        }
        function portraitBackground(id) {
            return typeof id === "string" && /^[a-f0-9]{32}$/.test(id) ? overlay.cardArt["card/" + id + "/background"] || "" : ""
        }
        anchors.centerIn: Overlay.overlay
        width: Math.max(0, Math.min(825, overlay.width - 26))
        height: Math.max(0, Math.min(overlay.height - 26, boardContents.implicitHeight + topPadding + bottomPadding))
        padding: 18
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        onClosed: {
            encounter = null
            selected = null
            hoveredTile = null
            focusedTile = null
        }
        background: Rectangle {
            radius: 11
            border.color: "#bc8849"
            gradient: Gradient {
                GradientStop { position: 0; color: "#fa342415" }
                GradientStop { position: 1; color: "#fd19120e" }
            }
        }
        contentItem: Flickable {
            id: boardScroll
            contentWidth: width
            contentHeight: boardContents.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            ColumnLayout {
                id: boardContents
                width: boardScroll.width
                spacing: 13
                GridLayout {
                    id: encounterHeader
                    Layout.fillWidth: true
                    columns: width >= 470 ? 2 : 1
                    columnSpacing: 18
                    rowSpacing: 12
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredWidth: encounterHeader.columns === 2 ? encounterHeader.width * .55 : encounterHeader.width
                        Layout.preferredHeight: Math.min(298, width * (encounterHeader.columns === 2 ? .77 : .55))
                        radius: 9
                        border.color: "#e1b268"
                        gradient: Gradient {
                            GradientStop { position: 0; color: "#a9743b" }
                            GradientStop { position: .52; color: "#553622" }
                            GradientStop { position: 1; color: "#ad753b" }
                        }
                        Item {
                            anchors.fill: parent
                            anchors.margins: 5
                            clip: true
                            Image {
                                anchors.fill: parent
                                source: monsterBoard.portraitBackground(monsterBoard.encounter?.artId)
                                fillMode: Image.PreserveAspectCrop
                                asynchronous: true
                            }
                            Image {
                                anchors.fill: parent
                                source: monsterBoard.portrait(monsterBoard.encounter?.artId)
                                fillMode: Image.PreserveAspectFit
                                asynchronous: true
                            }
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.preferredWidth: encounterHeader.columns === 2 ? encounterHeader.width * .41 : encounterHeader.width
                        spacing: 9
                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                Layout.fillWidth: true
                                text: monsterBoard.encounter?.name ?? ""
                                textFormat: Text.PlainText
                                color: "#ffdfae"
                                font.pixelSize: 24
                                font.bold: true
                                wrapMode: Text.Wrap
                            }
                            Label {
                                visible: monsterBoard.encounter?.level > 0
                                text: visible ? "等级 " + Number(monsterBoard.encounter.level) : ""
                                color: "#8dd6f0"
                                font.bold: true
                            }
                            ToolButton {
                                text: "×"
                                Accessible.name: "关闭怪物预览"
                                palette.buttonText: "#ffe2bb"
                                background: Rectangle {
                                    color: parent.hovered ? "#594125" : "transparent"
                                    radius: 4
                                }
                                onClicked: monsterBoard.close()
                            }
                        }
                        Label {
                            Layout.fillWidth: true
                            text: monsterBoard.encounter?.subtitle ?? ""
                            visible: !!text.length
                            textFormat: Text.PlainText
                            color: "#dcb995"
                            wrapMode: Text.Wrap
                        }
                        Flow {
                            Layout.fillWidth: true
                            Layout.preferredHeight: implicitHeight
                            visible: monsterBoard.rewards.length > 0
                            spacing: 8
                            Repeater {
                                model: monsterBoard.rewards
                                delegate: Rectangle {
                                    required property var modelData
                                    width: rewardRow.implicitWidth + 14
                                    height: 28
                                    color: "#271c12"
                                    radius: 4
                                    border.color: "#654627"
                                    Row {
                                        id: rewardRow
                                        anchors.centerIn: parent
                                        spacing: 5
                                        Image {
                                            width: 18
                                            height: 18
                                            anchors.verticalCenter: parent.verticalCenter
                                            visible: status === Image.Ready
                                            source: overlay.cardArt[parent.parent.modelData.icon] || ""
                                            fillMode: Image.PreserveAspectFit
                                        }
                                        Label {
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: parent.parent.modelData.label + " " + parent.parent.modelData.value
                                            color: "#f4c58a"
                                        }
                                    }
                                }
                            }
                        }
                        Rectangle {
                            id: healthBar
                            objectName: "monsterHealthBar"
                            readonly property int capWidth: 17
                            Layout.fillWidth: true
                            Layout.preferredHeight: 23
                            visible: monsterBoard.encounter?.health > 0
                            radius: 4
                            border.color: "#80572c"
                            color: "#2a2115"
                            Rectangle {
                                objectName: "monsterHealthTrack"
                                anchors.fill: parent
                                // Tuck the fill beneath the inner edge of each cap.
                                anchors.leftMargin: healthBar.capWidth - 4
                                anchors.rightMargin: healthBar.capWidth - 4
                                anchors.topMargin: 3
                                anchors.bottomMargin: 3
                                clip: true
                                gradient: Gradient {
                                    GradientStop { position: 0; color: "#375b36" }
                                    GradientStop { position: 1; color: "#203c26" }
                                }
                                Image {
                                    anchors.fill: parent
                                    source: overlay.cardArt["health-fill"] || ""
                                }
                                Image {
                                    anchors.fill: parent
                                    source: overlay.cardArt["health-gloss"] || ""
                                    opacity: .16
                                }
                            }
                            Repeater {
                                model: 2
                                delegate: Image {
                                    required property int index
                                    anchors.top: parent.top
                                    anchors.bottom: parent.bottom
                                    x: index === 0 ? 0 : parent.width - width
                                    width: healthBar.capWidth
                                    mirror: index === 1
                                    source: overlay.cardArt["health-end"] || ""
                                }
                            }
                            Label {
                                anchors.centerIn: parent
                                text: parent.visible ? "生命值  " + Number(monsterBoard.encounter.health) : ""
                                color: "#e6f1c6"
                                font.bold: true
                                style: Text.Outline
                                styleColor: "#18271b"
                            }
                        }
                        Item {
                            id: skillTiles
                            objectName: "monsterSkills"
                            Layout.fillWidth: true
                            Layout.preferredHeight: skillRows.implicitHeight
                            visible: monsterBoard.skills.length > 0
                            readonly property int perRow: Math.max(1, Math.floor((width + skillRows.spacing) / (54 + skillRows.spacing)))
                            Column {
                                id: skillRows
                                width: parent.width
                                spacing: 8
                                Repeater {
                                    model: Math.ceil(monsterBoard.skills.length / skillTiles.perRow)
                                    delegate: Row {
                                        id: skillRow
                                        objectName: "monsterSkillRow"
                                        required property int index
                                        readonly property int first: index * skillTiles.perRow
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        spacing: skillRows.spacing
                                        Repeater {
                                            model: monsterBoard.skills.slice(skillRow.first, skillRow.first + skillTiles.perRow)
                                            delegate: MonsterTile { width: 54; height: 54 }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                Flickable {
                    id: itemStrip
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.max(92, Math.min(156, width * .25)) + (interactive ? 7 : 0)
                    visible: monsterBoard.items.length > 0
                    contentWidth: itemTiles.width
                    contentHeight: itemTiles.height
                    interactive: contentWidth > width
                    clip: true
                    flickableDirection: Flickable.HorizontalFlick
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.horizontal: ScrollBar { policy: itemStrip.interactive ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff }
                    Row {
                        id: itemTiles
                        readonly property real slot: Math.max(42, Math.min(itemStrip.height / 2,
                            (itemStrip.width - Math.max(0, monsterBoard.items.length - 1) * spacing) / Math.max(1, monsterBoard.slots)))
                        spacing: 5
                        Repeater {
                            model: monsterBoard.items
                            delegate: MonsterTile {
                                width: itemTiles.slot * monsterBoard.cardSpan(modelData)
                                height: itemStrip.height - (itemStrip.interactive ? 7 : 0)
                            }
                        }
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    visible: !!monsterBoard.selected && !monsterBoard.inspectedTile
                    Label {
                        Layout.fillWidth: true
                        text: String(monsterBoard.selected?.name ?? "").slice(0, 100)
                        visible: !!text.length
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: "#f7d09e"
                        font.bold: true
                    }
                    Label {
                        Layout.fillWidth: true
                        text: cardNote.lines(monsterBoard.selected?.details).slice(0, 8)
                            .map(line => cardNote.nativeEffect(line)).join("<br>")
                        visible: !!text.length
                        textFormat: Text.RichText
                        wrapMode: Text.Wrap
                        color: "#e1c3a0"
                    }
                }
            }
        }
    }

    component MonsterTile: AbstractButton {
        id: tile
        required property var modelData
        readonly property bool skill: modelData?.skill === true
        objectName: skill ? "monsterSkillTile" : "monsterItemTile"
        readonly property bool hasTier: monsterBoard.tierColors[modelData?.tier] !== undefined
        readonly property color rim: monsterBoard.tierColors[modelData?.tier] ?? "#b79261"
        text: String(modelData?.name ?? "").slice(0, 100)
        Accessible.name: text
        hoverEnabled: true
        onHoveredChanged: {
            if (hovered) monsterBoard.hoveredTile = tile
            else if (monsterBoard.hoveredTile === tile) monsterBoard.hoveredTile = null
        }
        onVisualFocusChanged: {
            if (visualFocus) monsterBoard.focusedTile = tile
            else if (monsterBoard.focusedTile === tile) monsterBoard.focusedTile = null
        }
        onClicked: monsterBoard.selected = modelData
        background: Rectangle {
            visible: nativeFrame.status !== Image.Ready
            radius: tile.skill ? width / 2 : 5
            border.color: tile.hovered || tile.activeFocus ? Qt.lighter(tile.rim, 1.2) : tile.rim
            border.width: tile.hovered || tile.activeFocus ? 2 : 1
            gradient: Gradient {
                GradientStop { position: 0; color: Qt.darker(tile.rim, 1.2) }
                GradientStop { position: .52; color: Qt.darker(tile.rim, 3.2) }
                GradientStop { position: 1; color: Qt.darker(tile.rim, 1.5) }
            }
            Rectangle {
                anchors.fill: parent
                anchors.margins: tile.skill ? 4 : 3
                radius: tile.skill ? width / 2 : 3
                color: "#1b1510"
                border.color: Qt.darker(tile.rim, 1.7)
            }
        }
        contentItem: Item {
            Image {
                id: artwork
                anchors.fill: parent
                anchors.margins: tile.skill ? 6 : 5
                source: monsterBoard.portrait(tile.modelData?.artId)
                fillMode: tile.skill ? Image.PreserveAspectFit : Image.PreserveAspectCrop
                asynchronous: true
                clip: true
            }
            Image {
                id: nativeFrame
                anchors.fill: parent
                source: tile.skill || !tile.hasTier ? "" : overlay.cardArt[
                    "item-frame-" + monsterBoard.cardSpan(tile.modelData) + "-" + tile.modelData.tier] || ""
                asynchronous: true
            }
            Rectangle {
                anchors.fill: parent
                radius: tile.skill ? width / 2 : 4
                color: "transparent"
                border.color: "#fff1bc"
                border.width: 1
                visible: nativeFrame.status === Image.Ready && (tile.hovered || tile.activeFocus)
            }
            Label {
                anchors.fill: parent
                anchors.margins: 5
                visible: artwork.status !== Image.Ready
                text: tile.text
                textFormat: Text.PlainText
                color: "#efd4af"
                wrapMode: Text.WrapAnywhere
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
                maximumLineCount: tile.skill ? 2 : 4
                font.pixelSize: tile.skill ? 10 : 12
            }
        }
    }

    Item {
        id: cardNote
        objectName: "spectateCardNote"
        parent: monsterBoard.visible ? Overlay.overlay : overlay
        z: monsterBoard.visible ? 10 : 0
        readonly property Item boardTile: monsterBoard.visible ? monsterBoard.inspectedTile : null
        readonly property var card: monsterBoard.visible ? boardTile?.modelData : overlay.inspectedCard
        visible: !overlay.drawing && !!card && (monsterBoard.visible || overlay.canInspect)
        readonly property string cardId: card?.id || card?.artId || ""
        // CardData.Tier is ETier: Bronze is 0 and Legendary is 4.
        readonly property int tier: card?.tier ?? 0
        readonly property color rim: ["#bb7c45", "#bac7df", "#f7c36a", "#97d8ed", "#f0864d"][tier] ?? "#a5784c"
        readonly property color glint: tier === 3 ? "#e8f8ff" : tier === 4 ? "#ffe29c" : Qt.lighter(rim, 1.28)
        readonly property color rimShade: tier === 4 ? "#a23928" : Qt.darker(rim, 2.25)
        readonly property var upgrades: list(card?.upgrades, 6)
        readonly property var enchants: list(card?.enchantments, 24)
        readonly property bool isItem: !card?.skill && (!card?.kind || card.kind === "item")
        readonly property bool isMonster: card?.kind === "monster"
        readonly property bool showEnchants: isItem && overlay.inspectEnchants && (!boardTile || enchants.length > 0)
        readonly property var activeLines: lines(card?.active)
        readonly property var passiveLines: lines(card?.passive)
        readonly property var legacyLines: !activeLines.length && !passiveLines.length ? lines(card?.details) : []
        readonly property string cooldown: typeof card?.cooldown === "string" ? card.cooldown.slice(0, 10) : ""
        readonly property string clockArt: artSource("clock-" + tier) || artSource("clock-face")
        readonly property var chips: [card?.size].concat(list(card?.types, 6))
            .filter(label => typeof label === "string" && label.length > 0)
        readonly property string heroes: list(card?.heroes, 4)
            .filter(label => typeof label === "string" && label.length > 0).join(" / ").slice(0, 70)
        readonly property var heroKeys: list(card?.heroKeys, 4)
        readonly property string heroArt: heroKeys.length === 1 && typeof heroKeys[0] === "string" ? heroSource(heroKeys[0]) : ""
        readonly property real scrollLimit: Math.max(0, note.implicitHeight + 24 - height)
        property real scrollOffset: 0
        onCardIdChanged: scrollOffset = 0
        onBoardTileChanged: scrollOffset = 0
        onShowEnchantsChanged: scrollOffset = 0
        onScrollLimitChanged: scrollOffset = Math.min(scrollLimit, scrollOffset)
        readonly property rect targetRect: boardTile ? boardTile.mapToItem(parent, 0, 0, boardTile.width, boardTile.height) : Qt.rect(
            overlay.videoRect.x + (card?.rect?.[0] ?? 0) * overlay.videoRect.width,
            overlay.videoRect.y + (card?.rect?.[1] ?? 0) * overlay.videoRect.height,
            (card?.rect?.[2] ?? 0) * overlay.videoRect.width, (card?.rect?.[3] ?? 0) * overlay.videoRect.height)
        readonly property real viewWidth: parent?.width ?? overlay.width
        readonly property real viewHeight: parent?.height ?? overlay.height
        readonly property real targetRight: targetRect.x + targetRect.width
        readonly property bool fitsRight: targetRight + width + 20 <= viewWidth
        readonly property bool fitsLeft: targetRect.x - width - 20 >= 0
        width: Math.min(396, Math.max(1, viewWidth - 16))
        height: Math.min(note.implicitHeight + 24, Math.max(1, viewHeight - 16))
        x: Math.max(8, Math.min(viewWidth - width - 8,
            fitsRight ? targetRight + 12 : fitsLeft ? targetRect.x - width - 12 : targetRect.x))
        y: Math.max(8, Math.min(viewHeight - height - 8, boardTile && !fitsRight && !fitsLeft
            ? (targetRect.y >= height + 20 ? targetRect.y - height - 12 : targetRect.y + targetRect.height + 12)
            : targetRect.y))
        clip: true

        function outline(inset) {
            const right = width - inset, bottom = height - inset
            const cut = Math.min(11 - inset, width / 2, height / 2)
            return `M ${inset + cut},${inset} L ${right - cut},${inset} ${right},${inset + cut} `
                + `${right},${bottom - cut} ${right - cut},${bottom} ${inset + cut},${bottom} `
                + `${inset},${bottom - cut} ${inset},${inset + cut} Z`
        }

        function escaped(text) {
            return typeof text === "string"
                ? text.slice(0, 500).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;") : ""
        }

        function formatEffect(effect) {
            const accents = { "伤害": "#ff735b", "暴击率": "#ff735b", "暴击": "#ff735b", "加速": "#59ded2", "冷却时间": "#59ded2",
                "飞行": "#ffdb65", "弹药": "#ffad58", "装填": "#ffad58", "怒火": "#ff659e", "暴怒": "#ff659e",
                "治疗": "#a3e86c", "生命值": "#a3e86c" }
            return escaped(effect).replace(/(?:\d+(?:\.\d+)?%?\s*)?(伤害|暴击率|暴击|加速|冷却时间|飞行|弹药|装填|怒火|暴怒|治疗|生命值)/g,
                (text, keyword) => '<font color="' + accents[keyword] + '">' + text + '</font>')
        }

        function lines(value) {
            return typeof value === "string" ? value.slice(0, 4400).split(/\n+/).filter(line => line.trim().length) : []
        }

        function list(value, limit) {
            return value && typeof value === "object" && Number.isSafeInteger(value.length)
                ? Array.prototype.slice.call(value, 0, limit) : []
        }

        function artSource(key) {
            const url = overlay.cardArt[key]
            return typeof url === "string" ? url : ""
        }

        function heroSource(key) {
            const code = key.toLowerCase()
            const aliases = { doo: "dooley", jul: "jules", kar: "karnok", pyg: "pygmalien", ste: "stelle", dra: "thedragons", van: "vanessa" }
            return artSource("hero/" + (aliases[code] || code))
        }

        function nativeEffect(value) {
            const symbols = { fusion: "»", damage: "✦", haste: "◴", flying: "➤", fly: "➤",
                ammo: "▮▮▮", burn: "♨", poison: "◆", rage: "◉", cooldown: "◷", critchance: "◎",
                crit: "◎", criticalhit: "◎", shield: "◇", heal: "✚", health: "✚", slow: "◴", freeze: "❄", charge: "ϟ" }
            const iconColors = { damage: "#ff735b", critchance: "#ff735b", crit: "#ff735b", criticalhit: "#ff735b",
                haste: "#59ded2", cooldown: "#59ded2", flying: "#ffdb65", fly: "#ffdb65", ammo: "#ffad58", rage: "#ff659e" }
            if (!/<(?:color=|sprite\s+)/i.test(value)) return formatEffect(value)
            return value.split(/(<[^<>]+>)/g).map(part => {
                const color = /^<color=(#[a-f0-9]{6})>$/i.exec(part)
                if (color) return '<font color="' + color[1] + '">'
                if (/^<\/color>$/i.test(part)) return "</font>"
                const sprite = /^<sprite\s+name\s*=\s*["']?([a-z0-9_-]{1,48})["']?\s*\/?>$/i.exec(part)
                if (sprite) {
                    const key = sprite[1].toLowerCase().replace(/[_-]/g, "")
                    if (key === "fusion") return '<font color="#a9d5d8"><b>»</b></font>'
                    const iconKey = key === "critchance" || key === "criticalhit" ? "crit" : key === "fly" ? "flying" : key
                    const image = artSource(iconKey)
                    if (image) return '<img src="' + image + '" width="16" height="16">'
                    return symbols[key] ? '<font color="' + (iconColors[key] || "#ffdaae") + '"><b>' + symbols[key] + '</b></font>' : ""
                }
                return formatEffect(part)
            }).join("")
        }

        function legacyEffect(line) {
            const row = upgrades.find(candidate => typeof candidate?.before === "string" &&
                typeof candidate?.after === "string" && Array.isArray(candidate.values) &&
                Array.isArray(candidate.tiers) && candidate.values.includes(line.slice(candidate.before.length,
                    line.length - candidate.after.length)) && line.startsWith(candidate.before) && line.endsWith(candidate.after))
            if (!row) return formatEffect(line)
            const palette = ["#B46241", "#C0C0C0", "#FFD700", "#00FFFF", "#FF4500"]
            const values = row.values.slice(0, 5).map((value, index) => {
                const color = palette[row.tiers[index]] || "#ffe0b6"
                return '<font color="' + color + '">' + escaped(value) + '</font>'
            })
            return formatEffect(row.before) + values.join(' <font color="#a9d5d8">»</font> ') + formatEffect(row.after)
        }

        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeColor: "#251409"
                strokeWidth: 2
                fillGradient: LinearGradient {
                    y2: cardNote.height
                    GradientStop { position: 0; color: "#f9402a15" }
                    GradientStop { position: .43; color: "#fa2b1e12" }
                    GradientStop { position: 1; color: "#fc181008" }
                }
                PathSvg { path: cardNote.outline(1) }
            }
            ShapePath {
                strokeColor: cardNote.rimShade
                strokeWidth: 1
                fillColor: "transparent"
                PathSvg { path: cardNote.outline(6) }
            }
            ShapePath {
                strokeWidth: -1
                fillRule: ShapePath.OddEvenFill
                fillGradient: LinearGradient {
                    y2: cardNote.height
                    GradientStop { position: 0; color: cardNote.glint }
                    GradientStop { position: .18; color: cardNote.rimShade }
                    GradientStop { position: .68; color: cardNote.rim }
                    GradientStop { position: 1; color: cardNote.glint }
                }
                PathSvg { path: cardNote.outline(2) + " " + cardNote.outline(cardNote.tier === 3 || cardNote.tier === 4 ? 5 : 3.5) }
            }
        }
        Column {
            id: note
            x: 16
            y: 12 - cardNote.scrollOffset
            spacing: 9
            width: parent.width - 32
            Flow {
                width: parent.width
                spacing: 5
                visible: cardNote.chips.length > 0
                Repeater {
                    model: cardNote.chips
                    delegate: Label {
                        required property string modelData
                        text: modelData.slice(0, 24)
                        textFormat: Text.PlainText
                        color: "#ddd0f0"
                        font.pixelSize: 12
                        leftPadding: 7
                        rightPadding: 7
                        topPadding: 3
                        bottomPadding: 3
                        background: Rectangle { radius: 3; color: "#493849" }
                    }
                }
            }
            Row {
                width: parent.width
                spacing: 10
                Column {
                    width: parent.width - (affiliation.visible ? affiliation.width + parent.spacing : 0)
                    spacing: 3
                    Text {
                        width: parent.width
                        text: cardNote.card?.name || ""
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: "#ffe0b6"
                        style: Text.Outline
                        styleColor: "#170e08"
                        font.pixelSize: 25
                        font.bold: true
                    }
                    Text {
                        visible: typeof cardNote.card?.subtitle === "string" && cardNote.card.subtitle.length > 0
                        width: parent.width
                        text: visible ? cardNote.card.subtitle.slice(0, 100) : ""
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: "#e4c6a0"
                        font.pixelSize: 13
                        font.bold: true
                    }
                }
                Item {
                    id: affiliation
                    visible: heroEmblem.visible || cardNote.heroes.length > 0
                    width: heroEmblem.visible ? 50 : Math.min(heroText.implicitWidth, parent.width * .32)
                    height: heroEmblem.visible ? 44 : 24
                    Accessible.name: cardNote.heroes
                    Image {
                        id: heroEmblem
                        anchors.fill: parent
                        visible: status === Image.Ready
                        source: cardNote.heroArt
                        fillMode: Image.PreserveAspectFit
                    }
                    Text {
                        id: heroText
                        anchors.fill: parent
                        visible: !heroEmblem.visible
                        text: cardNote.heroes
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        horizontalAlignment: Text.AlignRight
                        verticalAlignment: Text.AlignVCenter
                        font.pixelSize: 12
                        color: "#e6c58c"
                    }
                }
            }
            Rectangle { width: parent.width; height: 1; color: Qt.darker(cardNote.rim, 1.55) }
            Text {
                visible: cardNote.isMonster && (cardNote.card.level > 0 || cardNote.card.gold > 0 || cardNote.card.experience > 0)
                width: parent.width
                text: visible ? [cardNote.card.level > 0 ? "等级 " + Number(cardNote.card.level) : "",
                    cardNote.card.gold > 0 ? "金币 " + Number(cardNote.card.gold) : "",
                    cardNote.card.experience > 0 ? "经验 " + Number(cardNote.card.experience) : ""].filter(Boolean).join("   ·   ") : ""
                color: "#ffd08a"
                font.pixelSize: 14
                wrapMode: Text.Wrap
            }
            Row {
                visible: !cardNote.showEnchants && (cardNote.activeLines.length > 0 || cooldownBadge.visible)
                width: parent.width
                spacing: 12
                Rectangle {
                    id: cooldownBadge
                    visible: cardNote.cooldown.length > 0
                    width: 70
                    height: 63
                    radius: height / 2
                    color: "transparent"
                    border.width: clockFace.visible ? 0 : 1
                    border.color: cardNote.rim
                    gradient: Gradient {
                        GradientStop { position: 0; color: clockFace.visible ? "transparent" : "#61462d" }
                        GradientStop { position: .55; color: clockFace.visible ? "transparent" : "#271c15" }
                        GradientStop { position: 1; color: clockFace.visible ? "transparent" : "#120e12" }
                    }
                    Image {
                        id: clockFace
                        anchors.fill: parent
                        source: cardNote.clockArt
                        visible: status === Image.Ready
                        fillMode: Image.PreserveAspectFit
                    }
                    Item {
                        id: clockDial
                        readonly property real diskSize: clockFace.visible ? Math.min(clockFace.paintedWidth, clockFace.paintedHeight)
                            : cooldownBadge.height
                        width: diskSize
                        height: diskSize
                        anchors.centerIn: parent
                        anchors.horizontalCenterOffset: clockFace.visible ? (diskSize - clockFace.paintedWidth) / 2 : 0
                        Text {
                            objectName: "cooldownNumber"
                            width: parent.width
                            y: parent.height * .43 - height / 2
                            horizontalAlignment: Text.AlignHCenter
                            text: cardNote.cooldown
                            color: "#fff9ee"
                            style: Text.Outline
                            styleColor: "#120e0a"
                            font.pixelSize: text.length > 4 ? 19 : 24
                            font.bold: true
                        }
                        Text {
                            width: parent.width
                            y: parent.height * .71 - height / 2
                            horizontalAlignment: Text.AlignHCenter
                            text: "秒"
                            color: "#edb46d"
                            font.pixelSize: 11
                            font.bold: true
                        }
                    }
                }
                Column {
                    width: parent.width - (cooldownBadge.visible ? cooldownBadge.width + parent.spacing : 0)
                    spacing: 7
                    Text {
                        visible: cooldownBadge.visible && !!cardNote.card?.cooldownComparison
                        width: parent.width
                        text: visible ? "升级冷却  " + cardNote.nativeEffect(cardNote.card.cooldownComparison) + " 秒" : ""
                        textFormat: Text.StyledText
                        wrapMode: Text.Wrap
                        color: "#e2b978"
                        font.pixelSize: 13
                    }
                    Repeater { model: cardNote.activeLines; delegate: EffectLine { text: cardNote.nativeEffect(modelData) } }
                }
            }
            Rectangle {
                visible: !cardNote.showEnchants && cardNote.activeLines.length > 0 && cardNote.passiveLines.length > 0
                width: parent.width
                height: 1
                color: "#654a30"
            }
            Repeater {
                model: cardNote.showEnchants ? [] : cardNote.passiveLines
                delegate: EffectLine { text: cardNote.nativeEffect(modelData) }
            }
            Repeater {
                model: cardNote.showEnchants ? [] : cardNote.legacyLines
                delegate: EffectLine { text: cardNote.legacyEffect(modelData) }
            }
            Text {
                visible: cardNote.showEnchants
                text: "附魔效果"
                color: "#d5ad77"
                font.pixelSize: 13
                font.bold: true
            }
            Repeater {
                model: cardNote.showEnchants ? cardNote.enchants : []
                delegate: Text {
                    required property var modelData
                    width: note.width
                    text: '<font color="#edc283"><b>' + cardNote.escaped(modelData?.name)
                        + (modelData?.current ? " · 当前" : "") + '</b></font>　' + cardNote.formatEffect(modelData?.effect)
                    textFormat: Text.StyledText
                    wrapMode: Text.Wrap
                    color: "#f0d1ab"
                    font.pixelSize: 14
                }
            }
            Text {
                visible: cardNote.showEnchants && !cardNote.enchants.length
                text: "暂无可显示的附魔效果"
                color: "#d2b08a"
                font.pixelSize: 13
            }
            Text {
                visible: cardNote.isItem && !cardNote.showEnchants && cardNote.enchants.length > 0
                text: "按住 " + overlay.enchantShortcutLabel + " 查看此物品附魔效果"
                color: "#d2b08a"
                font.pixelSize: 12
            }
            Text {
                visible: cardNote.isMonster && overlay.canInspectMonster
                text: "右键查看怪物的物品与技能"
                color: "#d2b08a"
                font.pixelSize: 12
            }
        }
    }

    component EffectLine: Text {
        required property string modelData
        width: parent.width
        textFormat: Text.StyledText
        wrapMode: Text.Wrap
        color: "#ffdaae"
        style: Text.Outline
        styleColor: "#1b110a"
        font.pixelSize: 16
        font.bold: true
    }

    Shape {
        visible: overlay.showViewerPointer && !overlay.drawing
        x: overlay.cursor.x - 1
        y: overlay.cursor.y - 1
        width: 23
        height: 24
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: "#321d0a"
            strokeWidth: 1.8
            fillGradient: LinearGradient {
                y2: 22
                GradientStop { position: 0; color: "#fff8df" }
                GradientStop { position: 1; color: "#dfab59" }
            }
            PathSvg { path: "M 1.5,1.5 L 21,10.5 L 13.5,11.8 L 14.5,19 L 10.4,21 L 8.6,14.1 L 4.2,18.7 Z" }
        }
    }
}
