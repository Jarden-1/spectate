import QtQuick
import QtQuick.Controls
import QtTest
import "../../../qml/spectate/annotations" as Annotations

Rectangle {
    id: fixture
    width: 640
    height: 480
    color: "black"
    readonly property alias strokeInput: layer

    Annotations.SpectateMarks {
        id: marks
        roomUrl: ""
        token: ""
        receiving: false
        hosting: false
        showOthers: true
        frameNow: () => 2200
        memberName: () => ""
    }
    Annotations.SpectateMarkLayer {
        id: layer
        anchors.fill: parent
        videoRect: Qt.rect(40, 50, 500, 300)
        drawing: false
        marks: marks
        frameNow: marks.frameNow
    }

    SignalSpy { id: boardArtRequest; target: layer; signalName: "requestBoardArt" }

    Component {
        id: captureLayer
        Rectangle {
            x: 390
            y: 350
            width: 220
            height: 110
            color: "black"

            Annotations.SpectateMarkLayer {
                anchors.fill: parent
                videoRect: Qt.rect(20, 10, 180, 90)
                drawing: false
                marks: fixture.strokeInput.marks
                frameNow: fixture.strokeInput.frameNow
                mirroredAnnotations: fixture.strokeInput
            }
        }
    }

    TestCase {
        name: "SpectateMarks"
        when: windowShown

        function cleanup() {
            marks.receiving = false
            marks.roomUrl = ""
            marks.token = ""
            marks.pollTimeoutMs = 20000
            layer.drawing = false
            layer.canInspect = false
            layer.canInspectMonster = false
            layer.inspectEnchants = false
            layer.cardArt = ({})
            marks.cardSnapshots = []
            marks.visibleMarks = []
            marks.pending = []
        }

        function mockTransport() {
            const sent = []
            marks.createPollRequest = () => ({
                open() {}, setRequestHeader() {}, send() {}, abort() {}
            })
            marks.createMarkRequest = () => ({
                aborted: false, readyState: 0, status: 0,
                open() {}, setRequestHeader() {},
                send(body) { this.body = JSON.parse(body); sent.push(this) },
                abort() { this.aborted = true },
                finish(status) {
                    this.status = status
                    this.readyState = XMLHttpRequest.DONE
                    this.onreadystatechange()
                }
            })
            marks.roomUrl = "http://localhost/rooms/test/annotations"
            marks.token = "one"
            marks.receiving = true
            marks.ready = true
            return sent
        }

        function test_oneLostSegmentCoveredWithoutJoiningSeparateStrokes() {
            const sent = mockTransport()
            layer.previousSegment = []
            layer.stroke = 1
            layer.points = Array.from({length: 24}, (_, i) => [i / 100, 0.2])
            layer.flushTrail()
            compare(sent.length, 1)
            compare(sent[0].body.points.length, 6)
            layer.points = layer.points.concat([[0.4, 0.2], [0.5, 0.2]])
            layer.flushTrail()
            sent[0].finish(429)
            tryCompare(sent, "length", 2)
            compare(sent[1].body.points.slice(0, 6), sent[0].body.points)
            compare(sent[1].body.points[7][0], 0.5)
            verify(sent[1].body.points.length <= 12)
            sent[1].finish(200)
            layer.drawing = true
            mousePress(layer, 100, 120, Qt.LeftButton)
            compare(layer.previousSegment.length, 0)
            mouseRelease(layer, 100, 120, Qt.LeftButton)
        }

        function test_legacyRateLimitRetriesTailOnlyOnce() {
            const sent = mockTransport()
            verify(marks.sendMark("trail", 2200, [[0,0],[1,1]], 1))
            sent[0].finish(429)
            tryCompare(sent, "length", 2)
            compare(sent[1].body, sent[0].body)
            sent[1].finish(429)
            wait(150)
            compare(sent.length, 2)
            compare(marks.limited, 2)
        }

        function test_rejoiningCancelsLayerRetry() {
            layer.drawing = true
            mousePress(layer, 100, 120, Qt.LeftButton)
            mouseMove(layer, 210, 190)
            mouseRelease(layer, 210, 190, Qt.LeftButton)
            const sent = mockTransport()
            wait(150)
            compare(sent.length, 0)
            compare(layer.points.length, 0)
            compare(layer.previousSegment.length, 0)
        }

        function test_stalledPostsAreBoundedAndTimeOut() {
            const sent = mockTransport()
            for (let i = 1; i <= 10; ++i)
                verify(marks.sendMark("point", 2200, [[0.1, 0.2]], i))
            compare(marks.queuedMarks.length, 4)
            tryCompare(sent, "length", 3)
            tryCompare(marks, "failed", 3, 2500)
            compare(marks.queuedMarks.length, 0)
            compare(marks.skipped, 7)
            verify(sent.every(request => request.aborted))
        }

        function test_latePostCannotRetryIntoNewRoom() {
            const sent = mockTransport()
            verify(marks.sendMark("point", 2200, [[0,0]], 1))
            verify(marks.sendMark("point", 2200, [[1,1]], 2))
            marks.token = "two"
            verify(sent[0].aborted)
            sent[0].finish(429)
            wait(100)
            compare(sent.length, 1)
            compare(marks.limited, 0)
            compare(marks.queuedMarks.length, 0)
        }

        function test_releasingShortcutFinishesAnActiveStroke() {
            layer.drawing = true
            mousePress(layer, 100, 120, Qt.LeftButton)
            verify(layer.dragging)
            mouseMove(layer, 220, 190)
            verify(layer.hasLocalTrail)
            layer.drawing = false
            verify(!layer.dragging)
            compare(layer.localTrail[layer.localTrail.length - 1][0], 0.36)
            verify(layer.hasLocalTrail)
            mouseRelease(layer, 220, 190, Qt.LeftButton)
            verify(!layer.dragging)
        }

        function test_captureMirrorsLocalStrokeInItsOwnVideoRect() {
            const output = createTemporaryObject(captureLayer, fixture)
            verify(output)
            layer.drawing = true
            mousePress(layer, 100, 120, Qt.LeftButton)
            mouseMove(layer, 220, 190)
            const trace = findChild(output, "spectateMirroredLaserTrace")
            verify(trace)
            tryCompare(trace, "route", "M 21.6,21.0 L 64.8,42.0")
            compare(trace.opacity, 1)
            mouseRelease(layer, 220, 190, Qt.LeftButton)
            tryCompare(trace, "opacity", 0)
            tryCompare(trace, "route", "")
        }

        function test_pollTimeoutRecoversAndIgnoresPreviousRoom() {
            marks.pollTimeoutMs = 80
            marks.pollRetryMs = 5
            marks.createPollRequest = () => ({
                readyState: 0, status: 0, responseText: "", aborted: false,
                open(method, url) { this.url = url },
                setRequestHeader(name, value) { this.authorization = value },
                send() {},
                abort() { this.aborted = true },
                finish(cursor) {
                    this.readyState = XMLHttpRequest.DONE
                    this.status = 200
                    this.responseText = JSON.stringify({ cursor, enabled: true, selfColor: 0, peers: [], events: [] })
                    this.onreadystatechange()
                }
            })
            marks.roomUrl = "http://localhost/rooms/one/annotations"
            marks.token = "one"
            marks.receiving = true
            marks.pollEvents()
            const hung = marks.pollRequest.active
            verify(!!hung)
            tryVerify(() => hung.aborted && marks.pollRequest.active !== null)
            const recovery = marks.pollRequest.active
            verify(recovery !== hung)
            compare(recovery.url, marks.roomUrl + "?since=0")
            hung.finish(17)
            compare(marks.cursor, 0)
            recovery.finish(3)
            compare(marks.cursor, 3)
            verify(marks.ready)
            marks.pollEvents()
            const previous = marks.pollRequest.active
            marks.roomUrl = "http://localhost/rooms/two/annotations"
            marks.token = "two"
            verify(previous.aborted)
            marks.pollEvents()
            const current = marks.pollRequest.active
            compare(current.authorization, "Bearer two")
            previous.finish(19)
            compare(marks.cursor, 0)
            current.finish(4)
            compare(marks.cursor, 4)
        }

        function receiveTrail(frame) {
            marks.finishPoll({ status: 200, responseText: JSON.stringify({
                cursor: 1, selfColor: 0, peers: ["host"], events: [
                    { kind: "trail", peer: "host", color: 1, frame, stroke: 1, age: 0,
                      points: [[0.2, 0.3], [0.4, 0.5]] }
                ]
            }) }, false)
        }

        function test_alignedTrailIsVisibleOnReceipt() {
            receiveTrail(2200)
            compare(marks.visibleMarks.length, 1)
            compare(marks.pending.length, 0)
        }

        function test_waitingTrailIsVisibleWhenSubmittedFrameCatchesUp() {
            receiveTrail(2300)
            compare(marks.pending.length, 1)
            compare(marks.visibleMarks.length, 0)
            marks.renderMarks(2219)
            compare(marks.pending.length, 1)
            marks.renderMarks(2220)
            compare(marks.visibleMarks.length, 1)
            compare(marks.pending.length, 0)
        }

        function test_dragPaintsBeforeNetworkAndFades() {
            layer.drawing = true
            mousePress(layer, 100, 160)
            mouseMove(layer, 150, 160)
            mouseMove(layer, 210, 180)
            tryVerify(() => {
                const picture = grabImage(layer)
                return picture.red(149, 160) > 220 && picture.red(180, 170) > 220
                    && picture.red(148, 164) > picture.green(148, 164)
            })
            mouseRelease(layer, 210, 180)
            verify(layer.hasLocalTrail)
            wait(1300)
            verify(layer.hasLocalTrail)
            verify(grabImage(layer).red(150, 160) > 180)
            tryCompare(layer, "hasLocalTrail", false, 1500)
            verify(grabImage(layer).red(150, 160) < 100)
        }

        function test_guestStrokeUsesTheAssignedColor() {
            marks.localColor = 1
            layer.drawing = true
            compare(layer.laserColor, Qt.color(marks.colors[1]))
            mousePress(layer, 100, 160)
            mouseMove(layer, 190, 160)
            tryVerify(() => {
                const picture = grabImage(layer)
                return picture.blue(150, 160) > 220 && picture.blue(150, 160) > picture.red(150, 160)
            })
            mouseRelease(layer, 190, 160)
            tryCompare(layer, "hasLocalTrail", false, 3000)
            marks.reset()
            compare(layer.laserColor, Qt.color(marks.colors[0]))
        }

        function test_hoverShowsPrivateCard() {
            const output = createTemporaryObject(captureLayer, fixture)
            verify(output)
            const card = { id: "diamond", name: "测试物品", details: "获得10怒火\n增加飞行时间",
                tier: 3, rect: [.15, .25, .16, .4], size: "小型", types: ["工具"], heroes: ["卡诺克"], heroKeys: ["KAR"], cooldown: "3.9",
                active: "获得<sprite name=Rage><color=#B46241>20</color> <sprite name=Fusion> <color=#C0C0C0>30</color> <sprite name=Fusion> <color=#FFD700>40</color> <sprite name=Fusion> <color=#00FFFF>50</color>怒火",
                passive: "暴击时装填此物品",
                enchantments: [{ name: "寒冰", effect: "冻结一件物品", current: true }] }
            marks.cardSnapshots = [{ frame: 2080, items: [card] }]
            layer.canInspect = true
            layer.cursor = Qt.point(130, 160)
            tryCompare(layer, "inspectedCard", card)
            const note = findChild(layer, "spectateCardNote")
            const outputNote = findChild(output, "spectateCardNote")
            verify(outputNote.visible)
            compare(outputNote.cardId, note.cardId)
            compare(outputNote.targetRect.x, 47)
            compare(note.chips.join(" / "), "小型 / 工具")
            compare(note.cooldown, "3.9")
            compare(note.heroes, "卡诺克")
            const progression = note.nativeEffect(note.activeLines[0] + "<script>")
            verify(progression.indexOf("<script>") === -1)
            verify(progression.indexOf("&lt;script&gt;") >= 0)
            verify(progression.includes('<font color="#FFD700">40</font>'))
            verify(progression.includes('<font color="#00FFFF">50</font>'))
            compare((progression.match(/»/g) || []).length, 3)
            compare(note.nativeEffect("第二行</COLOR>"), "第二行")
            compare(note.nativeEffect("<color=#FFD700>40"), '<font color="#FFD700">40</font>')
            compare(note.passiveLines[0], "暴击时装填此物品")
            const localIcon = Qt.resolvedUrl("../../../qml/icons/info.svg").toString()
            layer.cardArt = ({ "rage": localIcon, "hero/karnok": localIcon })
            compare(note.heroArt, localIcon)
            verify(note.nativeEffect(note.activeLines[0]).includes('<img src="' + localIcon + '"'))
            layer.inspectEnchants = true
            verify(note.showEnchants)
            compare(note.enchants[0].name, "寒冰")
            layer.inspectEnchants = false
            verify(!note.showEnchants)
            layer.cursor = Qt.point(142, 160)
            compare(layer.inspectedCard, card)
            layer.cursor = Qt.point(420, 160)
            compare(layer.inspectedCard, null)
            verify(!outputNote.visible)
        }

        function test_monsterInspectionStaysOnViewer() {
            const portrait = "11111111111111111111111111111111"
            const itemArt = "22222222222222222222222222222222"
            const skillArt = "33333333333333333333333333333333"
            const encounter = { id: "monster", artId: portrait, name: "焚毁机器人", kind: "monster", details: "战斗", tier: 2,
                rect: [.2, .25, .3, .4], level: 10, gold: 4, experience: 3, health: 2325, loot: 1,
                lineup: [{ name: "测试技能", artId: skillArt, active: "获得护盾", tier: 3, skill: true },
                    { name: "测试物品", artId: itemArt, span: 3, tier: 2, cooldown: "4.0", size: "大型",
                        types: ["地产"], active: "减速3件物品1秒", passive: "触发减速时加速", skill: false }] }
            const event = { id: "event", name: "测试遭遇", kind: "event", details: "测试遭遇的描述", tier: 0,
                rect: [.6, .25, .2, .4] }
            marks.cardSnapshots = [{ frame: 2080, items: [encounter, event] }]
            layer.canInspect = true
            layer.canInspectMonster = true
            const board = findChild(layer, "spectateMonsterBoard")
            boardArtRequest.clear()
            layer.cursor = Qt.point(380, 160)
            tryCompare(layer, "inspectedCard", event)
            const note = findChild(layer, "spectateCardNote")
            compare(note.legacyLines[0], "测试遭遇的描述")
            mouseClick(layer, 380, 160, Qt.RightButton)
            verify(!board.visible)
            compare(boardArtRequest.count, 0)
            mouseClick(layer, 150, 160, Qt.RightButton)
            tryCompare(board, "visible", true)
            verify(layer.monsterBoardOpen)
            compare(board.encounter.name, "焚毁机器人")
            compare(board.rewards.map(reward => reward.value), [4, 3, 1])
            const portraitPane = findChild(board.contentItem, "monsterPortraitPane")
            const portraitFrame = findChild(portraitPane, "monsterPortraitFrame")
            const portraitForeground = findChild(portraitPane, "monsterPortraitForeground")
            const rewards = findChild(board.contentItem, "monsterRewardPanel")
            const title = findChild(board.contentItem, "monsterTitlePanel")
            const rewardLabel = findChild(rewards, "monsterRewardLabel")
            const rewardSlots = findChild(rewards, "monsterRewardSlots")
            compare(board.background, null)
            compare(title.parent, rewards.parent)
            tryVerify(() => title.height > 0 && Math.abs(title.y + title.height - rewards.y) <= 4)
            verify(rewardSlots.x >= rewardLabel.x + rewardLabel.width)
            verify(Math.abs(rewardSlots.y + rewardSlots.height / 2 - rewardLabel.y - rewardLabel.height / 2) <= 1)
            verify(portraitPane.height <= layer.height * .58 + 1)
            verify(portraitForeground.y + portraitForeground.height > portraitFrame.height * .98)
            verify(portraitForeground.z > portraitFrame.z && rewards.visible)
            compare(board.popupType, Popup.Item)
            compare(board.items[0].name, "测试物品")
            compare(board.skills[0].name, "测试技能")
            const experienceTray = findChild(portraitPane, "monsterExperienceTray")
            verify(experienceTray.z < portraitForeground.z)
            compare(findChild(title, "monsterTitleName").text, "焚毁机器人")
            tryVerify(() => experienceTray.visible && experienceTray.markerCount === 3)
            board.encounter = Object.assign({}, encounter, { experience: 4 })
            tryCompare(experienceTray, "markerCount", 4)
            board.encounter = Object.assign({}, encounter, { experience: 0 })
            tryVerify(() => !experienceTray.visible && experienceTray.markerCount === 0)
            board.encounter = encounter
            const health = findChild(board.contentItem, "monsterHealthBar")
            const info = findChild(board.contentItem, "monsterInfoPanel")
            const level = findChild(title, "monsterLevel")
            tryVerify(() => health.y - info.y - info.height >= 26)
            verify(health.width >= info.width)
            verify(level.mapToItem(title, level.width, 0).x > title.width)
            const track = findChild(health, "monsterHealthTrack")
            verify(health.visible && track.clip)
            verify(track.x > 0 && track.x < health.capWidth)
            compare(health.width - track.x - track.width, track.x)
            verify(track.y > 0 && track.y + track.height < health.height)
            const skillColumn = findChild(board.contentItem, "monsterSkills")
            const skillRow = findChild(skillColumn, "monsterSkillRow")
            tryVerify(() => skillColumn.width > skillRow.width &&
                Math.abs(skillRow.x + skillRow.width / 2 - skillColumn.width / 2) <= 1)
            const itemTile = findChild(board.contentItem, "monsterItemTile")
            const skillTile = findChild(board.contentItem, "monsterSkillTile")
            const carpet = findChild(board.contentItem, "monsterItemCarpet")
            verify(carpet.visible && carpet.z < itemTile.parent.parent.z)
            compare(itemTile.Accessible.name, "测试物品")
            compare(skillTile.Accessible.name, "测试技能")
            verify(itemTile.hasTier && skillTile.hasTier)
            verify(itemTile.rim !== skillTile.rim)
            const rimBeforeHover = grabImage(itemTile).pixel(Math.floor(itemTile.width / 2), 0)
            mouseMove(itemTile, itemTile.width / 2, itemTile.height / 2)
            tryVerify(() => note.visible && note.card?.name === "测试物品")
            verify(itemTile.hovered && !itemTile.highlightFrame)
            compare(grabImage(itemTile).pixel(Math.floor(itemTile.width / 2), 0), rimBeforeHover)
            compare(note.cooldown, "4.0")
            compare(note.chips.join(" / "), "大型 / 地产")
            compare(note.activeLines[0], "减速3件物品1秒")
            compare(note.passiveLines[0], "触发减速时加速")
            const digits = findChild(note, "cooldownNumber")
            compare(digits.horizontalAlignment, Text.AlignHCenter)
            compare(digits.width, digits.parent.width)
            verify(note.x >= 8 && note.x + note.width <= note.viewWidth - 8)
            mouseMove(layer, 5, 5)
            const sample = Qt.resolvedUrl("../../../qml/icons/info.svg").toString()
            layer.cardArt = ({
                "item-frame-3-2": sample, "skill-frame-3": sample,
                "encounter-frame-2": sample, "encounter-carpet": sample
            })
            tryCompare(itemTile.background, "visible", false)
            tryCompare(skillTile.background, "visible", false)
            tryCompare(portraitFrame, "status", Image.Ready)
            tryCompare(carpet, "status", Image.Ready)
            const frame = findChild(itemTile, "monsterTileFrame")
            const art = findChild(itemTile, "monsterTileArtwork")
            compare(frame.fillMode, Image.PreserveAspectFit)
            compare(art.fillMode, Image.PreserveAspectCrop)
            verify(Math.abs(frame.paintedWidth - frame.paintedHeight) <= 1)
            verify(art.width < frame.paintedWidth && art.height < frame.paintedHeight)
            const skillArtImage = findChild(skillTile, "monsterTileArtwork")
            const skillFrame = findChild(skillTile, "monsterTileFrame")
            verify(Math.abs(skillArtImage.width - skillFrame.paintedWidth * .70) <= 1)
            verify(Math.abs(itemTile.width / itemTile.height - 1.5) <= .01)
            const frameBeforeHover = grabImage(itemTile).pixel(Math.floor(itemTile.width / 2), 0)
            mouseMove(itemTile, itemTile.width / 2, itemTile.height / 2)
            tryVerify(() => note.visible && note.card?.name === "测试物品")
            compare(grabImage(itemTile).pixel(Math.floor(itemTile.width / 2), 0), frameBeforeHover)
            mouseMove(skillTile, skillTile.width / 2, skillTile.height / 2)
            tryVerify(() => note.visible && note.card?.name === "测试技能")
            compare(note.cooldown, "")
            compare(note.activeLines[0], "获得护盾")
            mouseMove(layer, 5, 5)
            tryVerify(() => !note.visible)
            compare(board.slots, 3)
            compare(boardArtRequest.count, 1)
            compare(boardArtRequest.signalArguments[0][0].join(","), [portrait, skillArt, itemArt].join(","))
            compare(marks.visibleMarks.length, 0)
            const skillRows = skillRow.parent
            const manySkills = Array.from({ length: 8 }, (_, i) => Object.assign({}, encounter.lineup[0], { name: "技能" + i }))
            board.encounter = Object.assign({}, encounter, { lineup: manySkills })
            verify(!carpet.visible)
            tryVerify(() => {
                const rows = skillRows.children.filter(child => child.objectName === "monsterSkillRow")
                return rows.length > 1 && rows.every(row => row.width > 0 &&
                    Math.abs(row.x + row.width / 2 - skillColumn.width / 2) <= 1)
            })
            mouseClick(layer, 5, 5)
            tryCompare(board, "visible", false)
            mouseClick(layer, 150, 160, Qt.RightButton)
            tryCompare(board, "visible", true)
            const keyboardTile = findChild(board.contentItem, "monsterItemTile")
            keyboardTile.forceActiveFocus(Qt.TabFocusReason)
            tryVerify(() => keyboardTile.visualFocus && keyboardTile.highlightFrame)
            keyClick(Qt.Key_Escape)
            tryCompare(board, "visible", false)
            verify(!layer.monsterBoardOpen)
            mouseClick(layer, 150, 160, Qt.RightButton)
            tryCompare(board, "visible", true)
            layer.canInspectMonster = false
            tryCompare(board, "visible", false)
        }

        function test_monsterBoardUsesFullScreenSpace() {
            const board = findChild(layer, "spectateMonsterBoard")
            const surface = Qt.createQmlObject("import QtQuick; Item { width: 1707; height: 1067 }", layer)
            try {
                board.surface = surface
                verify(board.width > surface.width * .70 && board.width < surface.width * .85)
                verify(board.skillSize > 69)
                surface.width = 410
                compare(board.width, 384)
                compare(board.skillSize, 69)
            } finally {
                board.surface = layer
                surface.destroy()
            }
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

        function test_marksUseVideoRectangle() {
            const point = layer.normalized(440, 260)
            fuzzyCompare(point.x, .8, .0001)
            fuzzyCompare(point.y, .7, .0001)
            verify(!layer.inside(layer.normalized(20, 260)))
            layer.videoRect = Qt.rect(80, 10, 320, 400)
            const newPoint = layer.normalized(336, 290)
            fuzzyCompare(newPoint.x, point.x, .0001)
            fuzzyCompare(newPoint.y, point.y, .0001)
            layer.videoRect = Qt.rect(40, 50, 500, 300)
        }
    }
}
