import QtQuick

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
    property bool guestsEnabled: true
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
        guestsEnabled = true
        cursor = 0
        pending = []
        visibleMarks = []
        cardSnapshots = []
        recentStrokes = []
        lastCardsKey = ""
        lastCardsAt = 0
        lastSend = 0
        layout = ""
        layoutSince = 0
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
            guestsEnabled = packet.enabled
            localColor = packet.selfColor
            cursor = packet.cursor
            const allowed = item => item.local || (showOthers && packet.peers.includes(item.peer)
                && (guestsEnabled || item.color === 0))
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
        schedulePoll(ready ? 0 : pollRetryMs)
    }

    function changePolicy(enabled) {
        if (hosting && ready) post({ kind: "policy", enabled })
    }

    function sendMark(kind, frame, points, stroke) {
        const stamp = Date.now()
        if (!ready || (!hosting && !guestsEnabled) || frame <= 0 || !points.length ||
                stamp - lastSend < 55) return false
        lastSend = stamp
        post({ kind, frame, points, stroke })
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

    function renderMarks() {
        now = Date.now()
        if (!visibleMarks.length && !pending.length) return
        const frame = frameNow()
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
