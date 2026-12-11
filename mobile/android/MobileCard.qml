import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: panel
    required property var card
    signal dismissed()
    property bool enchants: false
    readonly property var builtinArt: {
        const urls = {}
        const keys = ["ammo", "burn", "charge", "coins", "cooldown", "crit", "damage",
            "flying", "freeze", "haste", "heal", "health", "multicast", "poison",
            "rage", "regen", "reload", "shield", "slow", "xp", "clock-face",
            "hero/default", "hero/vanessa", "hero/dooley", "hero/jules", "hero/karnok",
            "hero/mak", "hero/pygmalien", "hero/stelle", "hero/thedragons"]
        for (const key of keys) urls[key] = "qrc:/spectate/card-art/" + key + ".png"
        return urls
    }
    modal: true
    padding: 8
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    width: Math.min(416, parent.width - 24)
    height: Math.min(note.preferredHeight + 62, parent.height - 16)
    x: Math.round((parent.width - width) / 2)
    y: Math.round((parent.height - height) / 2)
    onCardChanged: {
        enchants = false
        note.scrollOffset = 0
        if (card && !visible) open()
        else if (!card && visible) close()
    }
    onClosed: dismissed()

    background: Rectangle {
        color: "#271a10"
        radius: 12
        border.color: "#957051"
    }
    contentItem: ColumnLayout {
        spacing: 4
        SpectateCardNote {
            id: note
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: preferredHeight
            surface: panel.parent
            videoRect: Qt.rect(0, 0, 0, 0)
            cardArt: panel.builtinArt
            card: panel.card
            touchMode: true
            inspectEnchants: panel.enchants
            x: 0
            y: 0
            DragHandler {
                target: null
                enabled: note.scrollLimit > 0
                xAxis.enabled: false
                property real startScroll: 0
                onActiveChanged: if (active) startScroll = note.scrollOffset
                onActiveTranslationChanged: if (active)
                    note.scrollOffset = Math.max(0, Math.min(note.scrollLimit, startScroll - activeTranslation.y))
            }
        }
        RowLayout {
            Layout.fillWidth: true
            MobileButton {
                compact: true
                visible: note.enchants.length > 0 && note.isItem
                text: panel.enchants ? "物品效果" : "附魔效果"
                onClicked: panel.enchants = !panel.enchants
            }
            Item { Layout.fillWidth: true }
            MobileButton { compact: true; text: "关闭"; onClicked: panel.close() }
        }
    }
}
