import QtQuick
import QtTest
import "../qml" as Spectate

Rectangle {
    width: 640
    height: 480
    color: "black"

    Spectate.SpectateMarks {
        id: marks
        roomUrl: ""
        token: ""
        receiving: false
        hosting: false
        showOthers: true
        frameNow: () => 2200
        memberName: () => ""
    }
    Spectate.SpectateMarkLayer {
        id: layer
        anchors.fill: parent
        videoRect: Qt.rect(40, 50, 500, 300)
        drawing: false
        marks: marks
        frameNow: marks.frameNow
    }

    TestCase {
        name: "SpectateMarks"
        when: windowShown

        function cleanup() {
            layer.drawing = false
            layer.canInspect = false
            layer.showViewerPointer = false
            layer.inspectionModifier = 0
            marks.cardSnapshots = []
            marks.visibleMarks = []
        }

        function test_dragPaintsBeforeNetworkAndFades() {
            layer.drawing = true
            mousePress(layer, 100, 160)
            mouseMove(layer, 150, 160)
            mouseMove(layer, 210, 180)
            tryVerify(() => {
                const picture = grabImage(layer)
                return picture.red(149, 160) > 220 && picture.red(180, 170) > 220
            })
            mouseRelease(layer, 210, 180)
            verify(layer.hasLocalTrail)
            tryCompare(layer, "hasLocalTrail", false, 1800)
            verify(grabImage(layer).red(150, 160) < 100)
        }

        function test_hoverShowsPrivateCardAndPointer() {
            const card = { id: "diamond", name: "测试物品", details: "获得10怒火\n增加飞行时间",
                tier: 3, rect: [.15, .25, .16, .4], size: "小型", types: ["工具"], heroes: ["卡诺克"], cooldown: "3.9",
                upgrades: [{ before: "获得", after: "怒火", tiers: [2, 3], values: ["10", "15"] }],
                enchantments: [{ name: "寒冰", effect: "冻结一件物品", current: true }] }
            marks.cardSnapshots = [{ frame: 2080, items: [card] }]
            layer.canInspect = true
            layer.showViewerPointer = true
            layer.cursor = Qt.point(130, 160)
            tryCompare(layer, "inspectedCard", card)
            tryVerify(() => grabImage(layer).red(135, 166) > 180)
            const note = findChild(layer, "spectateCardNote")
            compare(note.chips.join(" / "), "小型 / 工具")
            compare(note.cooldown, "3.9")
            compare(note.heroes, "卡诺克")
            const progression = note.formatUpgrade({ before: "获得<script>", after: "怒火", tiers: [1, 2, 3, 4], values: ["20", "30", "40", "50"] })
            verify(progression.indexOf("<script>") === -1)
            verify(progression.indexOf("&lt;script&gt;") >= 0)
            verify(progression.indexOf("<u><b>40</b></u>") >= 0)
            layer.inspectionModifier = 2
            verify(note.showUpgrades && !note.showEnchants)
            compare(note.upgrades.length, 1)
            layer.inspectionModifier = 1
            verify(note.showEnchants && !note.showUpgrades)
            compare(note.enchants[0].name, "寒冰")
            layer.inspectionModifier = 0
            verify(!note.showEnchants && !note.showUpgrades)
            layer.cursor = Qt.point(142, 160)
            compare(layer.inspectedCard, card)
            layer.cursor = Qt.point(420, 160)
            compare(layer.inspectedCard, null)
        }

        function test_relayRejectsPreviousLayout() {
            marks.layoutSince = 2070
            const event = { kind: "trail", color: 3, label: "观众", points: [[.2, .3], [.4, .3]], expires: Date.now() + 500 }
            marks.pending = [Object.assign({ frame: 2000 }, event), Object.assign({ frame: 2160 }, event)]
            marks.renderMarks()
            compare(marks.visibleMarks.length, 1)
            verify(marks.visibleMarks[0].until - marks.now >= 900)
            const picture = grabImage(layer)
            verify(picture.blue(195, 140) > 170, "Relayed trail pixel: " + picture.pixel(195, 140))
        }
    }
}
