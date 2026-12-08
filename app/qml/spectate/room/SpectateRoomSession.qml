import QtQml

QtObject {
    id: session
    required property string endpoint
    required property string token
    required property bool ownsLease
    required property var peer
    property var createRequest: () => new XMLHttpRequest()
    property var createJoinAttempt: () => ""
    property int timeoutMs: 5000
    property int openTimeoutMs: 10000
    readonly property bool opening: !!openRequest.active
    readonly property bool closing: !!leaveRequest.active
    readonly property bool changing: !!changeRequest.active
    property bool openingAsHost: false
    property string openingCode: ""
    property string retryRoom: ""
    property string retryAttempt: ""

    signal snapshotReceived(var reply)
    signal membershipLost(var request)
    signal changeCompleted(var request, bool timedOut, bool valid)
    signal openCompleted(bool asHost, string code, var request, bool timedOut, var reply)
    signal leaveCompleted()

    function open(roomsEndpoint, asHost, code, body) {
        if (opening || closing) return false
        openingAsHost = asHost
        openingCode = code
        const target = asHost ? roomsEndpoint : roomsEndpoint + "/" + code + "/join"
        if (asHost) {
            retryRoom = ""
            retryAttempt = ""
        } else {
            if (retryRoom !== target || !retryAttempt) {
                retryRoom = target
                retryAttempt = createJoinAttempt()
            }
            if (retryAttempt)
                body = Object.assign({}, body, { joinAttempt: retryAttempt })
        }
        openRequest.send("POST", target, "", body)
        return true
    }

    function abandonOpening() {
        openRequest.cancel()
    }

    function leave() {
        if (token && !closing)
            leaveRequest.send("DELETE", endpoint + (ownsLease ? "" : "/session"), token)
        cancel()
    }

    function poll() {
        const peerId = peer()
        if (token && peerId && !pollRequest.active && !changing)
            pollRequest.send("POST", endpoint + "/session", token, { peer: peerId })
    }

    function change(method, suffix, body) {
        return ownsLease && sendChange(method, suffix, body)
    }

    function rename(peerId, nickname) {
        return sendChange("POST", "/members/" + peerId + "/nickname", { name: nickname })
    }

    function sendChange(method, suffix, body) {
        if (!token || changing) return false
        pollRequest.cancel()
        changeRequest.send(method, endpoint + suffix, token, body)
        return true
    }

    function cancel() {
        pollRequest.cancel()
        changeRequest.cancel()
    }

    readonly property SpectateRoomRequest openRequest: SpectateRoomRequest {
        createRequest: session.createRequest
        timeoutMs: session.openTimeoutMs
        onCompleted: (request, timedOut) => {
            const asHost = session.openingAsHost
            const expected = asHost ? 201 : 200
            const reply = !timedOut && request.status === expected ? snapshot(request) : null
            const valid = reply && typeof reply.link === "string" && reply.link.length > 0 &&
                typeof reply.token === "string" && reply.token.length > 0 &&
                (!asHost || (typeof reply.code === "string" && /^[23456789ABCDEFGHJKLMNPQRSTUVWXYZ]{8}$/.test(reply.code)))
            if (valid || (!timedOut && request.status >= 400 && request.status < 500 &&
                    request.status !== 408 && request.status !== 429)) {
                session.retryRoom = ""
                session.retryAttempt = ""
            }
            session.openCompleted(asHost, valid && asHost ? reply.code : session.openingCode,
                request, timedOut, valid ? reply : null)
        }
    }
    readonly property SpectateRoomRequest leaveRequest: SpectateRoomRequest {
        createRequest: session.createRequest
        timeoutMs: session.timeoutMs
        onCompleted: session.leaveCompleted()
    }
    readonly property SpectateRoomRequest pollRequest: SpectateRoomRequest {
        createRequest: session.createRequest
        timeoutMs: session.timeoutMs
        onCompleted: (request, timedOut) => {
            if (timedOut) return
            if (request.status === 200) {
                const reply = snapshot(request)
                if (reply) session.snapshotReceived(reply)
            } else if (request.status === 403 || request.status === 404) {
                session.membershipLost(request)
            }
        }
    }
    readonly property SpectateRoomRequest changeRequest: SpectateRoomRequest {
        createRequest: session.createRequest
        timeoutMs: session.timeoutMs
        onCompleted: (request, timedOut) => {
            const reply = !timedOut && request.status === 200 ? snapshot(request) : null
            if (reply) session.snapshotReceived(reply)
            session.changeCompleted(request, timedOut, !!reply)
            session.poll()
        }
    }
}
