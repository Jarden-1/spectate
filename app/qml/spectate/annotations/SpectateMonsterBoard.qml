import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts
import "../controls"

Popup {
    id: monsterBoard
    objectName: "spectateMonsterBoard"
    required property Item surface
    required property var cardArt
    required property var formatDetails
    property var encounter: null
    readonly property var lineup: Array.isArray(encounter?.lineup) ? encounter.lineup.slice(0, 20) : []
    readonly property var items: lineup.filter(entry => entry && !entry.skill)
    readonly property var skills: lineup.filter(entry => entry?.skill)
    readonly property int slots: items.reduce((sum, item) => sum + cardSpan(item), 0)
    readonly property real layoutScale: Math.max(1, width / 825)
    readonly property real skillSize: Math.round(69 * layoutScale)
    readonly property var tierColors: ["#db9467", "#c6d2e7", "#ffe079", "#95e8fa", "#ff9e62"]
    readonly property int encounterTier: tierColors[encounter?.tier] ? Number(encounter.tier) : 0
    readonly property real experienceReward: Number(encounter?.experience || 0)
    readonly property var rewards: [
        { label: "金币", value: Number(encounter?.gold || 0), icon: "reward-coins", fallback: "coins",
            frame: "reward-slot", ink: "#ffd15d" },
        { label: "经验", value: experienceReward, icon: "reward-xp", fallback: "xp",
            frame: "reward-slot-xp", ink: "#8de0ff" },
        { label: "战利品", value: Number(encounter?.loot || 0), icon: "reward-loot", fallback: "loot",
            frame: "reward-slot-loot", ink: "#f8d9ad" }
    ].filter(reward => reward.value > 0)
    property var selected: null
    property Item hoveredTile: null
    property Item focusedTile: null
    readonly property Item inspectedTile: hoveredTile || focusedTile
    function cardSpan(item) { return Math.max(1, Math.min(3, Number(item?.span) || 1)) }
    function portrait(id) {
        return typeof id === "string" && /^[a-f0-9]{32}$/.test(id) ? monsterBoard.cardArt["card/" + id] || "" : ""
    }
    function portraitBackground(id) {
        return typeof id === "string" && /^[a-f0-9]{32}$/.test(id) ? monsterBoard.cardArt["card/" + id + "/background"] || "" : ""
    }
    anchors.centerIn: Overlay.overlay
    width: Math.max(0, Math.min(surface.width - 26, 1440, Math.max(825, surface.width * .76)))
    height: Math.max(0, Math.min(surface.height - 26, boardContents.implicitHeight + topPadding + bottomPadding))
    padding: 8
    popupType: Popup.Item
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    onClosed: {
        encounter = null
        selected = null
        hoveredTile = null
        focusedTile = null
    }
    background: null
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
                readonly property int levelOverhang: Math.round(13 * monsterBoard.layoutScale)
                columnSpacing: Math.round(24 * monsterBoard.layoutScale)
                rowSpacing: 12
                Item {
                    id: portraitPane
                    objectName: "monsterPortraitPane"
                    Layout.fillWidth: true
                    Layout.preferredWidth: encounterHeader.columns === 2 ? encounterHeader.width * .61 : encounterHeader.width
                    Layout.preferredHeight: Math.min(390 * monsterBoard.layoutScale,
                        surface.height * (encounterHeader.columns === 2 ? .58 : .39), width * .89)
                    Item {
                        anchors.verticalCenter: parent.verticalCenter
                        x: encounterHeader.columns === 2 ? Math.round(5 * monsterBoard.layoutScale)
                            : (parent.width - width) / 2
                        height: parent.height
                        width: Math.min(parent.width, height * 729 / 647)
                        Image {
                            id: portraitFrame
                            objectName: "monsterPortraitFrame"
                            anchors.fill: parent
                            source: monsterBoard.cardArt["encounter-frame-" + monsterBoard.encounterTier] || ""
                            fillMode: Image.PreserveAspectFit
                            asynchronous: true
                        }
                        SpectatePlate {
                            anchors.fill: parent
                            visible: portraitFrame.status !== Image.Ready
                            corner: 14
                            faceLight: "#6f4930"
                            faceDark: "#211612"
                        }
                        Image {
                            id: backdrop
                            anchors.fill: parent
                            anchors.margins: aperture.status === Image.Ready ? 0 : parent.width * .13
                            visible: aperture.status !== Image.Ready
                            source: monsterBoard.portraitBackground(monsterBoard.encounter?.artId)
                            fillMode: Image.PreserveAspectCrop
                            asynchronous: true
                        }
                        Image {
                            id: aperture
                            anchors.fill: parent
                            visible: false
                            source: monsterBoard.cardArt["encounter-mask"] || ""
                            fillMode: Image.PreserveAspectFit
                            asynchronous: true
                        }
                        MultiEffect {
                            anchors.fill: parent
                            visible: !backdrop.visible && backdrop.status === Image.Ready
                            source: backdrop
                            maskSource: aperture
                            maskEnabled: true
                        }
                        Image {
                            objectName: "monsterPortraitForeground"
                            x: parent.width * .106
                            y: parent.height * .007
                            width: parent.width * .79
                            height: parent.height * 1.02
                            z: 1
                            source: monsterBoard.portrait(monsterBoard.encounter?.artId)
                            fillMode: Image.PreserveAspectFit
                            asynchronous: true
                        }
                        Item {
                            id: experienceTray
                            objectName: "monsterExperienceTray"
                            anchors.horizontalCenter: parent.horizontalCenter
                            anchors.bottom: parent.bottom
                            anchors.bottomMargin: parent.height * .016
                            height: Math.round(Math.min(parent.width * .084, parent.width / Math.max(4, markerCount + 3)))
                            width: height * ([0, 1.54, 2.37, 3.20, 4, 4.92][markerCount]
                                ?? 1.1 + markerCount * .86)
                            readonly property int markerCount: experienceMarkers.count
                            visible: markerCount > 0
                            Accessible.role: Accessible.StaticText
                            Accessible.name: "经验奖励 " + monsterBoard.experienceReward
                            Rectangle {
                                anchors.fill: parent
                                radius: 3
                                color: "#252b32"
                                visible: experienceFrame.status !== Image.Ready
                            }
                            Image {
                                id: experienceFrame
                                objectName: "monsterExperienceFrame"
                                anchors.fill: parent
                                source: monsterBoard.cardArt["encounter-xp-bar-" + experienceTray.markerCount] || ""
                                fillMode: Image.PreserveAspectFit
                                asynchronous: true
                            }
                            Row {
                                anchors.centerIn: parent
                                spacing: Math.round(experienceTray.height * .055)
                                Repeater {
                                    id: experienceMarkers
                                    // Guard against an unbounded number of delegates from a room snapshot.
                                    model: Number.isInteger(monsterBoard.experienceReward) &&
                                        monsterBoard.experienceReward > 0 && monsterBoard.experienceReward <= 12
                                        ? monsterBoard.experienceReward : 0
                                    delegate: Item {
                                        objectName: "monsterExperienceGem"
                                        width: Math.round(experienceTray.height * .80)
                                        height: Math.round(experienceTray.height * .56)
                                        Image {
                                            id: experienceGem
                                            anchors.fill: parent
                                            source: monsterBoard.cardArt["encounter-xp-pip"] ||
                                                monsterBoard.cardArt["reward-xp"] || monsterBoard.cardArt["xp"] || ""
                                            fillMode: Image.PreserveAspectFit
                                            asynchronous: true
                                        }
                                        Rectangle {
                                            anchors.centerIn: parent
                                            width: parent.height * .64
                                            height: width
                                            rotation: 45
                                            color: "#4db6f5"
                                            visible: experienceGem.status !== Image.Ready
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignBottom
                    Layout.preferredWidth: encounterHeader.columns === 2 ? encounterHeader.width * .36 : encounterHeader.width
                    spacing: Math.round(11 * monsterBoard.layoutScale)
                    ColumnLayout {
                        id: infoPanel
                        objectName: "monsterInfoPanel"
                        Layout.fillWidth: true
                        readonly property int rightInset: levelBadge.visible ? encounterHeader.levelOverhang : 0
                        Layout.leftMargin: Math.round(5 * monsterBoard.layoutScale)
                        Layout.rightMargin: rightInset
                        spacing: -3
                        Pane {
                            id: titlePanel
                            objectName: "monsterTitlePanel"
                            Layout.fillWidth: true
                            horizontalPadding: 19
                            verticalPadding: 10
                            background: EncounterPlate {
                                artKey: "reward-title-" + monsterBoard.encounterTier
                                slice: monsterBoard.encounterTier === 4 ? 57 : 0
                            }
                            contentItem: Item {
                                implicitHeight: Math.max(titleLabels.implicitHeight, levelBadge.height)
                                ColumnLayout {
                                    id: titleLabels
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.rightMargin: levelBadge.visible ? levelBadge.width - encounterHeader.levelOverhang : 0
                                    anchors.verticalCenter: parent.verticalCenter
                                    Label {
                                        objectName: "monsterTitleName"
                                        Layout.fillWidth: true
                                        text: monsterBoard.encounter?.name ?? ""
                                        textFormat: Text.PlainText
                                        color: "#ffdfae"
                                        font.pixelSize: Math.round(22 * monsterBoard.layoutScale)
                                        font.bold: true
                                        wrapMode: Text.Wrap
                                    }
                                }
                                Item {
                                    id: levelBadge
                                    objectName: "monsterLevel"
                                    anchors.right: parent.right
                                    anchors.rightMargin: -(titlePanel.rightPadding + encounterHeader.levelOverhang)
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: Math.round(44 * monsterBoard.layoutScale)
                                    height: Math.round(width * .78)
                                    visible: monsterBoard.encounter?.level > 0
                                    Image { anchors.fill: parent; source: monsterBoard.cardArt["reward-level"] || "" }
                                    Image {
                                        anchors.fill: parent
                                        source: monsterBoard.cardArt["reward-level-frame-" + monsterBoard.encounterTier] || ""
                                    }
                                    Label {
                                        anchors.centerIn: parent
                                        text: String(monsterBoard.encounter?.level ?? "")
                                        Accessible.name: "等级 " + text
                                        color: "#8dd6f0"
                                        font.bold: true
                                        font.pixelSize: Math.round(levelBadge.height * .60)
                                    }
                                }
                            }
                        }
                        Pane {
                            id: rewardPanel
                            objectName: "monsterRewardPanel"
                            Layout.fillWidth: true
                            visible: monsterBoard.rewards.length > 0
                            horizontalPadding: 16
                            verticalPadding: Math.round(12 * monsterBoard.layoutScale)
                            background: EncounterPlate {
                                artKey: "reward-panel-" + monsterBoard.encounterTier
                                slice: 40
                            }
                            contentItem: RowLayout {
                                spacing: 8
                                Label {
                                    objectName: "monsterRewardLabel"
                                    Layout.alignment: Qt.AlignVCenter
                                    text: "奖励"
                                    color: "#ffdfae"
                                    font.bold: true
                                    font.pixelSize: Math.round(15 * monsterBoard.layoutScale)
                                }
                                Item { Layout.fillWidth: true }
                                Row {
                                    id: rewardSlots
                                    objectName: "monsterRewardSlots"
                                    Layout.alignment: Qt.AlignVCenter
                                    spacing: 7
                                    readonly property int slotSize: Math.max(32, Math.min(
                                        Math.round(56 * monsterBoard.layoutScale),
                                        Math.floor((rewardPanel.availableWidth - 52 - (monsterBoard.rewards.length - 1) * spacing)
                                            / Math.max(1, monsterBoard.rewards.length))))
                                    Repeater {
                                        model: monsterBoard.rewards
                                        delegate: Item {
                                            id: reward
                                            objectName: "monsterRewardSlot"
                                            required property var modelData
                                            width: rewardSlots.slotSize
                                            height: width
                                            Accessible.role: Accessible.StaticText
                                            Accessible.name: modelData.label + " " + modelData.value
                                            EncounterPlate {
                                                anchors.fill: parent
                                                artKey: monsterBoard.cardArt[reward.modelData.frame]
                                                    ? reward.modelData.frame : "reward-slot"
                                            }
                                            Image {
                                                id: rewardIcon
                                                anchors.horizontalCenter: parent.horizontalCenter
                                                anchors.top: parent.top
                                                anchors.topMargin: parent.height * .12
                                                width: parent.width * .82
                                                height: parent.height * .56
                                                source: monsterBoard.cardArt[reward.modelData.icon] ||
                                                    monsterBoard.cardArt[reward.modelData.fallback] || ""
                                                fillMode: Image.PreserveAspectFit
                                                asynchronous: true
                                            }
                                            Label {
                                                anchors.centerIn: rewardIcon
                                                visible: rewardIcon.status === Image.Null || rewardIcon.status === Image.Error
                                                text: reward.modelData.label
                                                color: "#f4c58a"
                                                font.pixelSize: Math.max(10, Math.round(reward.width * .23))
                                            }
                                            Label {
                                                objectName: "monsterRewardValue"
                                                anchors.horizontalCenter: parent.horizontalCenter
                                                anchors.verticalCenter: parent.bottom
                                                anchors.verticalCenterOffset: -Math.round(parent.height * .055)
                                                text: String(reward.modelData.value)
                                                color: reward.modelData.ink
                                                font.bold: true
                                                font.pixelSize: Math.round(parent.width * .28)
                                            }
                                        }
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
                        Layout.rightMargin: infoPanel.rightInset
                        Layout.topMargin: Math.round(22 * monsterBoard.layoutScale)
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
                                source: monsterBoard.cardArt["health-fill"] || ""
                            }
                            Image {
                                anchors.fill: parent
                                source: monsterBoard.cardArt["health-gloss"] || ""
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
                                source: monsterBoard.cardArt["health-end"] || ""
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
                        Layout.rightMargin: infoPanel.rightInset
                        Layout.topMargin: Math.round(6 * monsterBoard.layoutScale)
                        Layout.preferredHeight: skillRows.implicitHeight
                        visible: monsterBoard.skills.length > 0
                        readonly property int perRow: Math.max(1, Math.floor(
                            (width + skillRows.spacing) / (monsterBoard.skillSize + skillRows.spacing)))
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
                                        delegate: MonsterTile { width: monsterBoard.skillSize; height: width }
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
                readonly property real gutter: Math.round(13 * monsterBoard.layoutScale)
                readonly property real inset: Math.round(5 * monsterBoard.layoutScale)
                readonly property real widthBudget: width - 2 * gutter -
                    Math.max(0, monsterBoard.items.length - 1) * itemTiles.spacing
                readonly property real cardHeight: Math.max(92, Math.min(156 * monsterBoard.layoutScale,
                    surface.height * .26, 2 * widthBudget / Math.max(1, monsterBoard.slots)))
                Layout.preferredHeight: contentHeight + (interactive ? 7 : 0)
                visible: monsterBoard.items.length > 0
                contentWidth: Math.max(width, itemTiles.width + 2 * gutter)
                contentHeight: itemTiles.height + 2 * inset
                interactive: contentWidth > width
                clip: true
                flickableDirection: Flickable.HorizontalFlick
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.horizontal: ScrollBar { policy: itemStrip.interactive ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff }
                SpectatePlate {
                    parent: itemStrip
                    anchors.fill: parent
                    z: -1
                    visible: carpet.status !== Image.Ready
                    corner: 5
                    faceLight: "#29465d"
                    faceDark: "#182c3c"
                }
                Image {
                    id: carpet
                    objectName: "monsterItemCarpet"
                    parent: itemStrip
                    anchors.fill: parent
                    z: -1
                    source: monsterBoard.cardArt["encounter-carpet"] || ""
                    asynchronous: true
                }
                Row {
                    id: itemTiles
                    x: Math.max(itemStrip.gutter, (itemStrip.width - width) / 2)
                    y: itemStrip.inset
                    spacing: 5
                    Repeater {
                        model: monsterBoard.items
                        delegate: MonsterTile {
                            width: itemStrip.cardHeight * monsterBoard.cardSpan(modelData) / 2
                            height: itemStrip.cardHeight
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
                    text: monsterBoard.formatDetails(monsterBoard.selected?.details)
                    visible: !!text.length
                    textFormat: Text.RichText
                    wrapMode: Text.Wrap
                    color: "#e1c3a0"
                }
            }
        }
    }

    component EncounterPlate: Item {
        id: plate
        required property string artKey
        property int slice: 0
        SpectatePlate {
            anchors.fill: parent
            anchors.margins: sliced.status === BorderImage.Ready ? 4 : 0
            visible: plate.slice > 0 || art.status !== Image.Ready && sliced.status !== BorderImage.Ready
            opacity: sliced.status === BorderImage.Ready ? .90 : 1
            corner: 7
            faceLight: "#44301c"
            faceDark: "#21150e"
        }
        Image {
            id: art
            anchors.fill: parent
            source: plate.slice === 0 ? monsterBoard.cardArt[plate.artKey] || "" : ""
            asynchronous: true
        }
        BorderImage {
            id: sliced
            transformOrigin: Item.TopLeft
            scale: plate.slice > 0 ? Math.min(1, plate.width / (4 * plate.slice),
                plate.height / (4 * plate.slice), monsterBoard.layoutScale * .38) : 1
            width: scale > 0 ? plate.width / scale : 0
            height: scale > 0 ? plate.height / scale : 0
            source: plate.slice > 0 ? monsterBoard.cardArt[plate.artKey] || "" : ""
            border.left: plate.slice
            border.right: plate.slice
            border.top: plate.slice
            border.bottom: plate.slice
            asynchronous: true
        }
    }

    component MonsterTile: AbstractButton {
        id: tile
        required property var modelData
        readonly property bool skill: modelData?.skill === true
        objectName: skill ? "monsterSkillTile" : "monsterItemTile"
        readonly property bool hasTier: monsterBoard.tierColors[modelData?.tier] !== undefined
        readonly property color rim: monsterBoard.tierColors[modelData?.tier] ?? "#b79261"
        readonly property bool highlightFrame: skill ? hovered || activeFocus : visualFocus
        text: String(modelData?.name ?? "").slice(0, 100)
        Accessible.name: text
        padding: 0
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
            border.color: tile.highlightFrame ? Qt.lighter(tile.rim, 1.2) : tile.rim
            border.width: tile.highlightFrame ? 2 : 1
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
            id: tileFace
            readonly property bool hasFrame: nativeFrame.status === Image.Ready
            readonly property real frameWidth: hasFrame ? nativeFrame.paintedWidth : width
            readonly property real frameHeight: hasFrame ? nativeFrame.paintedHeight : height
            // The exported skill already has a round alpha channel. Fit that circle to the
            // opening, which is narrower on the more ornate frames.
            readonly property real skillDiameter: Math.min(frameWidth, frameHeight) *
                (hasFrame ? ([.82, .82, .83, .70, .68][tile.modelData?.tier] ?? .82) : .82)
            Image {
                id: artwork
                objectName: "monsterTileArtwork"
                x: (parent.width - width) / 2
                y: (parent.height - height) / 2 - (tile.skill ? 0 : tileFace.frameHeight * .018)
                width: tile.skill ? tileFace.skillDiameter : tileFace.frameWidth - tileFace.frameHeight * .069
                height: tile.skill ? width : tileFace.frameHeight * .91
                source: monsterBoard.portrait(tile.modelData?.artId)
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                clip: true
            }
            Image {
                id: nativeFrame
                objectName: "monsterTileFrame"
                anchors.fill: parent
                source: !tile.hasTier ? "" : monsterBoard.cardArt[(tile.skill ? "skill-frame-"
                    : "item-frame-" + monsterBoard.cardSpan(tile.modelData) + "-") + tile.modelData.tier] || ""
                fillMode: Image.PreserveAspectFit
                asynchronous: true
            }
            Rectangle {
                anchors.fill: parent
                radius: 4
                color: "transparent"
                border.color: "#fff1bc"
                border.width: 1
                visible: nativeFrame.status === Image.Ready && tile.visualFocus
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

}
