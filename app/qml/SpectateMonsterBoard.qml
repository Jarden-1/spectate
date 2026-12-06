import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts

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
    readonly property real skillSize: Math.round(54 * layoutScale)
    readonly property var tierColors: ["#db9467", "#c6d2e7", "#ffe079", "#95e8fa", "#ff9e62"]
    readonly property int encounterTier: tierColors[encounter?.tier] ? Number(encounter.tier) : 0
    readonly property var rewards: [
        { label: "金币", value: Number(encounter?.gold || 0), icon: "reward-coins", fallback: "coins", ink: "#ffd15d" },
        { label: "经验", value: Number(encounter?.experience || 0), icon: "reward-xp", fallback: "xp", ink: "#8de0ff" },
        { label: "战利品", value: Number(encounter?.loot || 0), icon: "reward-loot", fallback: "loot", ink: "#f8d9ad" }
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
    padding: 18
    popupType: Popup.Item
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    onClosed: {
        encounter = null
        selected = null
        hoveredTile = null
        focusedTile = null
    }
    background: SpectatePlate {
        corner: 12
        faceLight: "#302012"
        faceDark: "#190f0a"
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
                Item {
                    id: portraitPane
                    objectName: "monsterPortraitPane"
                    Layout.fillWidth: true
                    Layout.preferredWidth: encounterHeader.columns === 2 ? encounterHeader.width * .44 : encounterHeader.width
                    Layout.preferredHeight: Math.min(235 * monsterBoard.layoutScale, surface.height * .34, width * .89)
                    Item {
                        anchors.centerIn: parent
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
                            x: parent.width * .08
                            y: parent.height * .025
                            width: parent.width * .84
                            height: parent.height * .91
                            z: 1
                            source: monsterBoard.portrait(monsterBoard.encounter?.artId)
                            fillMode: Image.PreserveAspectFit
                            asynchronous: true
                        }
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.preferredWidth: encounterHeader.columns === 2 ? encounterHeader.width * .50 : encounterHeader.width
                    spacing: 8
                    Pane {
                        objectName: "monsterTitlePanel"
                        Layout.fillWidth: true
                        padding: 10
                        background: EncounterPlate { artKey: "reward-title-" + monsterBoard.encounterTier }
                        contentItem: RowLayout {
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 1
                                Label {
                                    Layout.fillWidth: true
                                    text: monsterBoard.encounter?.name ?? ""
                                    textFormat: Text.PlainText
                                    color: "#ffdfae"
                                    font.pixelSize: Math.round(22 * monsterBoard.layoutScale)
                                    font.bold: true
                                    wrapMode: Text.Wrap
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: monsterBoard.encounter?.subtitle ?? ""
                                    visible: !!text.length
                                    textFormat: Text.PlainText
                                    color: "#dcb995"
                                    wrapMode: Text.Wrap
                                }
                            }
                            Item {
                                objectName: "monsterLevel"
                                Layout.preferredWidth: 47
                                Layout.preferredHeight: 35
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
                                    font.pixelSize: 19
                                }
                            }
                        }
                    }
                    Pane {
                        objectName: "monsterRewardPanel"
                        Layout.fillWidth: true
                        visible: monsterBoard.rewards.length > 0
                        padding: 8
                        background: EncounterPlate { artKey: "reward-panel-" + monsterBoard.encounterTier }
                        contentItem: ColumnLayout {
                            spacing: 4
                            Label { text: "奖励"; color: "#ffdfae"; font.bold: true }
                            Flow {
                                Layout.fillWidth: true
                                Layout.preferredHeight: implicitHeight
                                spacing: 6
                                Repeater {
                                    model: monsterBoard.rewards
                                    delegate: Item {
                                        id: reward
                                        objectName: "monsterRewardSlot"
                                        required property var modelData
                                        width: 56
                                        height: 57
                                        Accessible.role: Accessible.StaticText
                                        Accessible.name: modelData.label + " " + modelData.value
                                        EncounterPlate { anchors.fill: parent; artKey: "reward-slot" }
                                        Column {
                                            anchors.centerIn: parent
                                            spacing: 1
                                            Item {
                                                anchors.horizontalCenter: parent.horizontalCenter
                                                width: 36
                                                height: 30
                                                Image {
                                                    id: rewardIcon
                                                    anchors.fill: parent
                                                    source: monsterBoard.cardArt[reward.modelData.icon] ||
                                                        monsterBoard.cardArt[reward.modelData.fallback] || ""
                                                    fillMode: Image.PreserveAspectFit
                                                    asynchronous: true
                                                }
                                                Label {
                                                    anchors.centerIn: parent
                                                    visible: rewardIcon.status === Image.Null || rewardIcon.status === Image.Error
                                                    text: reward.modelData.label
                                                    color: "#f4c58a"
                                                }
                                            }
                                            Label {
                                                anchors.horizontalCenter: parent.horizontalCenter
                                                text: String(reward.modelData.value)
                                                color: reward.modelData.ink
                                                font.bold: true
                                                font.pixelSize: 16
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
                readonly property real widthBudget: width - Math.max(0, monsterBoard.items.length - 1) * itemTiles.spacing
                readonly property real cardHeight: Math.max(92, Math.min(156 * monsterBoard.layoutScale,
                    surface.height * .26, 2 * widthBudget / Math.max(1, monsterBoard.slots)))
                Layout.preferredHeight: cardHeight + (interactive ? 7 : 0)
                visible: monsterBoard.items.length > 0
                contentWidth: Math.max(width, itemTiles.width)
                contentHeight: itemTiles.height
                interactive: contentWidth > width
                clip: true
                flickableDirection: Flickable.HorizontalFlick
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.horizontal: ScrollBar { policy: itemStrip.interactive ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff }
                Row {
                    id: itemTiles
                    x: Math.max(0, (itemStrip.width - width) / 2)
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
        SpectatePlate {
            anchors.fill: parent
            visible: art.status !== Image.Ready
            corner: 7
            faceLight: "#44301c"
            faceDark: "#21150e"
        }
        Image {
            id: art
            anchors.fill: parent
            source: monsterBoard.cardArt[plate.artKey] || ""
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
            Image {
                id: artwork
                objectName: "monsterTileArtwork"
                anchors.centerIn: parent
                // Fit the illustration to the painted opening, even if the frame is letterboxed.
                readonly property real frameWidth: nativeFrame.status === Image.Ready ? nativeFrame.paintedWidth : parent.width
                readonly property real frameHeight: nativeFrame.status === Image.Ready ? nativeFrame.paintedHeight : parent.height
                width: Math.max(0, frameWidth - 2 * (tile.skill ? 6 : Math.max(3, frameHeight * .03)))
                height: Math.max(0, frameHeight - 2 * (tile.skill ? 6 : Math.max(3, frameHeight * .036)))
                source: monsterBoard.portrait(tile.modelData?.artId)
                fillMode: Image.PreserveAspectFit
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
