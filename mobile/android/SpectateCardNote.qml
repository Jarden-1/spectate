import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes

Item {
    id: cardNote
    objectName: "spectateCardNote"
    required property Item surface
    required property rect videoRect
    required property var cardArt
    required property var card
    property Item boardTile: null
    property bool inspectEnchants: false
    property bool canInspectMonster: false
    property bool touchMode: false
    property string enchantShortcutLabel: "Ctrl"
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
    readonly property bool showEnchants: isItem && cardNote.inspectEnchants && (!boardTile || enchants.length > 0)
    readonly property var activeLines: lines(card?.active)
    readonly property var passiveLines: lines(card?.passive)
    readonly property var legacyLines: !activeLines.length && !passiveLines.length ? lines(card?.details) : []
    readonly property string cooldown: typeof card?.cooldown === "string" ? card.cooldown.slice(0, 10) : ""
    readonly property string clockArt: artSource("clock-" + tier) || artSource("clock-face")
    readonly property var chips: [card?.size].concat(list(card?.types, 6))
        .filter(label => typeof label === "string" && label.length > 0)
    readonly property string heroes: heroLabels()
    readonly property real scrollLimit: Math.max(0, note.implicitHeight + 24 - height)
    readonly property real preferredHeight: note.implicitHeight + 24
    property real scrollOffset: 0
    onCardIdChanged: scrollOffset = 0
    onBoardTileChanged: scrollOffset = 0
    onShowEnchantsChanged: scrollOffset = 0
    onScrollLimitChanged: scrollOffset = Math.min(scrollLimit, scrollOffset)
    readonly property rect targetRect: boardTile ? boardTile.mapToItem(parent, 0, 0, boardTile.width, boardTile.height) : Qt.rect(
        cardNote.videoRect.x + (card?.rect?.[0] ?? 0) * cardNote.videoRect.width,
        cardNote.videoRect.y + (card?.rect?.[1] ?? 0) * cardNote.videoRect.height,
        (card?.rect?.[2] ?? 0) * cardNote.videoRect.width, (card?.rect?.[3] ?? 0) * cardNote.videoRect.height)
    readonly property real viewWidth: parent?.width ?? surface.width
    readonly property real viewHeight: parent?.height ?? surface.height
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

    readonly property var effectStyles: ({
        "伤害": ["damage", "#ff735b"], "暴击率": ["crit", "#ff735b"], "暴击": ["crit", "#ff735b"],
        "加速": ["haste", "#6de2ed"], "冷却时间": ["cooldown", "#59ded2"], "飞行": ["flying", "#ffdb65"],
        "弹药": ["ammo", "#ffad58"], "装填": ["reload", "#ffad58"], "怒火": ["rage", "#ff659e"],
        "暴怒": ["rage", "#ff659e"], "治疗": ["heal", "#a3e86c"], "生命值": ["health", "#a3e86c"],
        "灼烧": ["burn", "#ff785c"], "剧毒": ["poison", "#8be83d"], "中毒": ["poison", "#8be83d"],
        "毒素": ["poison", "#8be83d"], "生命再生": ["regen", "#71e5b3"], "神灵再生": ["regen", "#71e5b3"],
        "再生": ["regen", "#71e5b3"], "护盾": ["shield", "#87ddec"],
        "减速": ["slow", "#dab1fa"], "冻结": ["freeze", "#87ddec"], "充能": ["charge", "#ffdb65"]
    })

    readonly property var effectPattern: new RegExp(
        "(?:[0-9]+(?:[.][0-9]+)?%?\\s*)?(" + Object.keys(effectStyles).join("|") + ")", "g")

    function formatEffect(effect, sprites = []) {
        return escaped(effect).replace(effectPattern, (text, keyword) => {
            const style = effectStyles[keyword]
            const image = sprites.includes(style[0]) ? "" : artSource(style[0])
            const icon = image ? ' <img src="' + image + '" width="14" height="14">' : ""
            return '<font color="' + style[1] + '">' + text + '</font>' + icon
        })
    }

    function lines(value) {
        return typeof value === "string" ? value.slice(0, 4400).split(/\n+/).filter(line => line.trim().length) : []
    }

    function list(value, limit) {
        return value && typeof value === "object" && Number.isSafeInteger(value.length)
            ? Array.prototype.slice.call(value, 0, limit) : []
    }

    function artSource(key) {
        const url = cardNote.cardArt[key]
        return typeof url === "string" ? url : ""
    }

    function heroLabels() {
        const labels = list(card?.heroes, 4)
        const names = labels.filter(label => typeof label === "string" && label.trim().length)
        const input = names.length ? names : list(card?.heroKeys, 4)
        const aliases = {
            doo: "杜丽", dooley: "杜丽", van: "瓦妮莎", vanessa: "瓦妮莎",
            jul: "朱尔斯", jules: "朱尔斯", kar: "卡诺克", karnok: "卡诺克",
            mak: "马克", pyg: "皮格马利翁", pygmalien: "皮格马利翁",
            ste: "斯黛尔", stelle: "斯黛尔", dra: "群龙", thedragons: "群龙"
        }
        return input.filter(label => typeof label === "string" && label.trim().length)
            .map(label => {
                const name = label.trim()
                const key = name.toLowerCase().replace(/[ _-]/g, "")
                return Object.prototype.hasOwnProperty.call(aliases, key) ? aliases[key] : name
            }).join(" / ").slice(0, 70)
    }

    function spriteKey(name) {
        const key = name.toLowerCase().replace(/[_-]/g, "")
        const aliases = { critchance: "crit", criticalhit: "crit", fly: "flying",
            toxic: "poison", poisoned: "poison", regeneration: "regen", regenerate: "regen" }
        return Object.prototype.hasOwnProperty.call(aliases, key) ? aliases[key] : key
    }

    function nativeEffect(value) {
        const symbols = { fusion: "»", damage: "✦", haste: "◴", flying: "➤", fly: "➤",
            ammo: "▮▮▮", burn: "♨", poison: "⚛", rage: "◉", cooldown: "◷", critchance: "◎",
            crit: "◎", criticalhit: "◎", shield: "◇", heal: "✚", health: "✚", slow: "◴", freeze: "❄",
            regen: "↻", charge: "ϟ" }
        const iconColors = { damage: "#ff735b", critchance: "#ff735b", crit: "#ff735b", criticalhit: "#ff735b",
            haste: "#6de2ed", cooldown: "#59ded2", flying: "#ffdb65", ammo: "#ffad58",
            rage: "#ff659e", poison: "#8be83d", regen: "#71e5b3" }
        if (!/<(?:\/?color\b|sprite\s+)/i.test(value)) return formatEffect(value)
        const spriteTag = /^<sprite\s+name\s*=\s*["']?([a-z0-9_-]{1,48})["']?\s*\/?>$/i
        const segments = value.split(/(<[^<>]+>)/g)
        const sprites = segments.map(part => spriteTag.exec(part)).filter(Boolean).map(match => spriteKey(match[1]))
        let colorDepth = 0
        const html = segments.map(part => {
            const color = /^<color=(#[a-f0-9]{6})>$/i.exec(part)
            if (color) {
                ++colorDepth
                return '<font color="' + color[1] + '">'
            }
            if (/^<\/color\s*>$/i.test(part)) {
                if (colorDepth === 0) return ""
                --colorDepth
                return "</font>"
            }
            const sprite = spriteTag.exec(part)
            if (sprite) {
                const key = spriteKey(sprite[1])
                if (key === "fusion") return '<font color="#a9d5d8"><b>»</b></font>'
                const image = artSource(key)
                if (image) return '<img src="' + image + '" width="16" height="16">'
                return symbols[key] ? '<font color="' + (iconColors[key] || "#ffdaae") + '"><b>' + symbols[key] + '</b></font>' : ""
            }
            return formatEffect(part, sprites)
        }).join("")
        return html + "</font>".repeat(colorDepth)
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
            Text {
                id: affiliation
                objectName: "cardHeroName"
                visible: cardNote.heroes.length > 0
                width: Math.min(implicitWidth, parent.width * .4)
                text: cardNote.heroes
                textFormat: Text.PlainText
                wrapMode: Text.WrapAnywhere
                horizontalAlignment: Text.AlignRight
                color: "#edcb91"
                font.pixelSize: 13
                font.bold: true
            }
        }
        Rectangle { width: parent.width; height: 1; color: Qt.darker(cardNote.rim, 1.55) }
        Text {
            visible: cardNote.isMonster && (cardNote.card.level > 0 || cardNote.card.gold > 0 || cardNote.card.experience > 0 || cardNote.card.loot > 0)
            width: parent.width
            text: visible ? [cardNote.card.level > 0 ? "等级 " + Number(cardNote.card.level) : "",
                cardNote.card.gold > 0 ? "金币 " + Number(cardNote.card.gold) : "",
                cardNote.card.experience > 0 ? "经验 " + Number(cardNote.card.experience) : "",
                cardNote.card.loot > 0 ? "战利品 " + Number(cardNote.card.loot) : ""].filter(Boolean).join("   ·   ") : ""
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
                    source: cardNote.cooldown ? cardNote.clockArt : ""
                    visible: status === Image.Ready
                    fillMode: Image.PreserveAspectFit
                }
                Item {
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
            visible: !cardNote.showEnchants && cardNote.card?.effectUnavailable === true
            width: parent.width
            text: "暂无可显示的效果"
            color: "#e4c6a0"
            font.pixelSize: 14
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
                    + (modelData?.current ? " · 当前" : "") + '</b></font>　' + cardNote.nativeEffect(typeof modelData?.effect === "string" ? modelData.effect : "")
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
            visible: !cardNote.touchMode && cardNote.isItem && !cardNote.showEnchants && cardNote.enchants.length > 0
            text: "按住 " + cardNote.enchantShortcutLabel + " 查看此物品附魔效果"
            color: "#d2b08a"
            font.pixelSize: 12
        }
        Text {
            visible: cardNote.isMonster && cardNote.canInspectMonster
            text: "右键查看怪物的物品与技能"
            color: "#d2b08a"
            font.pixelSize: 12
        }
    }

    component EffectLine: Text {
        required property string modelData
        width: parent ? parent.width : 0
        textFormat: Text.StyledText
        wrapMode: Text.Wrap
        color: "#ffdaae"
        style: Text.Outline
        styleColor: "#1b110a"
        font.pixelSize: 16
        font.bold: true
    }

}
