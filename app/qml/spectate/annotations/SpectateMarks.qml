import QtQuick
import "../room"

Item {
    id: marks
    visible: false
    required property string roomUrl
    required property string token
    required property bool receiving
    required property bool hosting
    required property bool showOthers
    required property var frameNow
    required property var memberName
    readonly property var colors: ["#ff233d", "#71d8fd", "#98e7a2", "#dbacff"]
    readonly property int trailDurationMs: 2200
    readonly property int pointDurationMs: 2500
    readonly property int fadeDurationMs: 500
    property bool ready: false
    property int cursor: 0
    property var pending: []
    property var visibleMarks: []
    property var cardSnapshots: []
    property var recentStrokes: []
    property int pollTimeoutMs: 20000 // The server holds a poll for up to 16 seconds.
    property int pollRetryMs: 1000
    property var createPollRequest: () => new XMLHttpRequest()
    readonly property SpectateRoomRequest pollRequest: SpectateRoomRequest {
        timeoutMs: marks.pollTimeoutMs
        createRequest: marks.createPollRequest
        onCompleted: (reply, timedOut) => marks.finishPoll(reply, timedOut)
    }
    property double lastSend: 0
    property var createMarkRequest: () => new XMLHttpRequest()
    property var queuedMarks: []
    Instantiator {
        id: senders
        model: 3
        delegate: SpectateRoomRequest {
            id: sender
            property var segment: null
            createRequest: marks.createMarkRequest
            timeoutMs: 1000
            onCompleted: (reply, timedOut) => {
                const item = sender.segment
                sender.segment = null
                marks.finishMark(item, timedOut ? 0 : reply.status)
            }
        }
    }
    property int limited: 0
    property int failed: 0
    property int accepted: 0
    property int skipped: 0
    property double lastCardsAt: 0
    property string lastCardsKey: ""
    property string layout: ""
    property double layoutSince: 0
    property int localColor: 0
    property double now: Date.now()
    property int shown: 0
    property int discarded: 0
    property int layoutDrops: 0
    property int timingDrops: 0
    property double delayTotal: 0

    signal sessionReset()

    onReceivingChanged: reset()
    onTokenChanged: reset()
    onRoomUrlChanged: reset()
    onShowOthersChanged: if (!showOthers) {
        pending = pending.filter(item => item.local)
        visibleMarks = visibleMarks.filter(item => item.local)
    }

    function reset() {
        pollRequest.cancel()
        pollDelay.stop()
        ready = false
        localColor = 0
        cursor = 0
        pending = []
        visibleMarks = []
        cardSnapshots = []
        recentStrokes = []
        lastCardsKey = ""
        lastCardsAt = 0
        lastSend = 0
        markPump.stop()
        queuedMarks = []
        for (let i = 0; i < senders.count; ++i) {
            const sender = senders.objectAt(i)
            sender.cancel()
            sender.segment = null
        }
        limited = failed = accepted = skipped = 0
        shown = discarded = layoutDrops = timingDrops = delayTotal = 0
        layout = ""
        layoutSince = 0
        sessionReset()
        schedulePoll(0)
    }

    function schedulePoll(delay) {
        if (!receiving || !token || !roomUrl) return
        pollDelay.interval = delay
        pollDelay.restart()
    }

    function post(body) {
        const request = new XMLHttpRequest()
        request.open("POST", roomUrl)
        request.setRequestHeader("Authorization", "Bearer " + token)
        request.setRequestHeader("Content-Type", "application/json")
        request.send(JSON.stringify(body))
    }

    function pollEvents() {
        if (receiving && token && roomUrl && !pollRequest.active)
            pollRequest.send("GET", roomUrl + "?since=" + cursor, token)
    }

    function finishPoll(reply, timedOut) {
        if (timedOut || reply.status !== 200) {
            if (!timedOut && reply.status === 400) cursor = 0
            ready = false
            schedulePoll(pollRetryMs)
            return
        }
        try {
            const packet = JSON.parse(reply.responseText)
            ready = true
            localColor = packet.selfColor
            cursor = packet.cursor
            const allowed = item => item.local || (showOthers && packet.peers.includes(item.peer))
            pending = pending.filter(allowed)
            visibleMarks = visibleMarks.filter(allowed)
            if (packet.cards) {
                const snapshot = packet.cards
                const nextLayout = snapshot.items.map(card => {
                    const [x, y, w, h] = card.rect
                    return card.id + ":" + Math.round((x + w / 2) * 16)
                        + ":" + Math.round((y + h / 2) * 16)
                }).sort().join("/")
                if (nextLayout !== layout) {
                    layout = nextLayout
                    layoutSince = snapshot.frame
                }
                cardSnapshots = cardSnapshots.concat([snapshot]).slice(-20)
            }
            for (const event of packet.events) {
                if (event.color === localColor || !allowed(event)) continue
                const member = memberName(event.peer)
                const key = event.peer + "/" + event.stroke
                event.label = recentStrokes.includes(key) ? "" : (member || (event.color === 0 ? "房主" : "观众"))
                recentStrokes = recentStrokes.concat([key]).slice(-80)
                event.received = Date.now()
                event.expires = event.received + 2200 - event.age
                pending.push(event)
            }
            pending = pending.slice(-96)
        } catch (_) {
            ready = false
        }
        if (ready && pending.length) renderMarks()
        schedulePoll(ready ? 0 : pollRetryMs)
    }

    function finishMark(item, status) {
        if (status === 200) ++accepted
        else if (status === 429) {
            ++limited
            // The next segment already includes this one. Only retry the tail.
            if (!item.retried && item.sent === lastSend && !queuedMarks.length &&
                    Date.now() - item.created < 210) {
                item.retried = true
                queuedMarks.push(item)
                lastSend = Date.now()
                markPump.restart()
            }
        } else ++failed
    }

    function pumpMarks() {
        const stamp = Date.now()
        while (queuedMarks.length && stamp - queuedMarks[0].created > 280) {
            queuedMarks.shift()
            ++skipped
        }
        if (!queuedMarks.length) {
            markPump.stop()
            return
        }
        if (stamp - lastSend < 60) return
        for (let i = 0; i < senders.count; ++i) {
            const sender = senders.objectAt(i)
            if (sender.active) continue
            const item = queuedMarks.shift()
            item.sent = lastSend = stamp
            sender.segment = item
            sender.send("POST", roomUrl, token, item.body)
            break
        }
    }

    Timer {
        id: markPump
        interval: 32
        repeat: true
        onTriggered: marks.pumpMarks()
    }

    function sendMark(kind, frame, points, stroke) {
        const stamp = Date.now()
        if (!ready || !receiving || !token || !roomUrl || frame <= 0 || !points.length) return false
        if (queuedMarks.length >= 4) {
            queuedMarks.shift()
            ++skipped
        }
        queuedMarks.push({ body: { kind, frame, points, stroke }, created: stamp })
        if (!markPump.running) markPump.start()
        pumpMarks()
        if (kind === "point") {
            const item = { local: true, color: localColor, kind, points, label: "", until: stamp + pointDurationMs }
            visibleMarks = visibleMarks.concat([item]).slice(-64)
        }
        return true
    }

    function sendCards(snapshot) {
        if (!hosting || !ready || !snapshot || !snapshot.cards) return
        const key = JSON.stringify(snapshot.cards)
        const stamp = Date.now()
        if (lastCardsKey === key && stamp - lastCardsAt < 1050) return
        lastCardsKey = key
        lastCardsAt = stamp
        post({ kind: "cards", frame: snapshot.frame, cards: snapshot.cards })
    }

    function cardAt(point, frame) {
        if (frame <= 0) return null
        for (let i = cardSnapshots.length - 1; i >= 0; --i) {
            const snapshot = cardSnapshots[i]
            if (snapshot.frame > frame) continue
            if (frame - snapshot.frame > 1450) break
            return snapshot.items.find(card => {
                const rect = card.rect
                return point.x >= rect[0] && point.x <= rect[0] + rect[2] &&
                       point.y >= rect[1] && point.y <= rect[1] + rect[3]
            }) || null
        }
        return null
    }

    function renderMarks(frame = frameNow()) {
        now = Date.now()
        if (!visibleMarks.length && !pending.length) return
        const next = visibleMarks.filter(mark => mark.until > now &&
            (mark.local || (frame > 0 && !(layoutSince > mark.frame && frame >= layoutSince))))
        const waiting = []
        for (const mark of pending) {
            if (mark.expires <= now || (layoutSince > mark.frame && frame >= layoutSince)) {
                ++discarded
                if (mark.expires <= now) ++timingDrops
                else ++layoutDrops
                continue
            }
            if (frame < mark.frame - 80) {
                waiting.push(mark)
                continue
            }
            const latestLayout = cardSnapshots[cardSnapshots.length - 1]
            const sameLayout = latestLayout && layoutSince <= mark.frame && Math.abs(frame - latestLayout.frame) < 1450
            if (frame - mark.frame > (sameLayout ? 2100 : hosting ? 440 : 320)) {
                ++discarded
                ++timingDrops
                continue
            }
            mark.until = now + (mark.kind === "point" ? pointDurationMs : trailDurationMs)
            next.push(mark)
            ++shown
            delayTotal += now - mark.received + mark.age
        }
        pending = waiting
        const visible = next.slice(-64)
        if (visible.length !== visibleMarks.length || visible.some((mark, index) => mark !== visibleMarks[index]))
            visibleMarks = visible
    }

    Timer { id: pollDelay; interval: 0; onTriggered: marks.pollEvents() }
    Timer {
        interval: 50
        running: marks.receiving && (marks.visibleMarks.length > 0 || marks.pending.length > 0)
        repeat: true
        onTriggered: marks.renderMarks()
    }
    Timer {
        interval: 15000
        running: marks.receiving
        repeat: true
        onTriggered: {
            if (marks.accepted || marks.limited || marks.failed || marks.skipped)
                console.info("Spectate marks: accepted=" + marks.accepted + ", limited=" + marks.limited
                    + ", failed=" + marks.failed + ", skipped=" + marks.skipped)
            marks.accepted = marks.limited = marks.failed = marks.skipped = 0
            if (marks.shown || marks.discarded)
                console.info("Spectate marks: shown=" + marks.shown + ", discarded=" + marks.discarded
                    + ", layout=" + marks.layoutDrops + ", timing=" + marks.timingDrops
                    + ", mean relay-to-render ms=" + (marks.shown ? Math.round(marks.delayTotal / marks.shown) : 0))
            marks.shown = 0
            marks.discarded = 0
            marks.layoutDrops = 0
            marks.timingDrops = 0
            marks.delayTotal = 0
        }
    }
}
