import QtQml

QtObject {
    id: session
    required property string endpoint
    required property string token
    required property bool ownsLease
    required property var peer
    readonly property bool changing: changeRequest.active

    signal snapshotReceived(var reply)
    signal membershipLost(var request)
    signal changeCompleted(var request, bool timedOut, bool valid)

    function poll() {
        const peerId = peer()
        if (token && peerId && !pollRequest.active && !changing)
            pollRequest.send("POST", endpoint + "/session", token, { peer: peerId })
    }

    function change(method, suffix, body) {
        if (!ownsLease || !token || changing) return
        pollRequest.cancel()
        changeRequest.send(method, endpoint + suffix, token, body)
    }

    function cancel() {
        pollRequest.cancel()
        changeRequest.cancel()
    }

    readonly property SpectateRoomRequest pollRequest: SpectateRoomRequest {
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
        onCompleted: (request, timedOut) => {
            const reply = !timedOut && request.status === 200 ? snapshot(request) : null
            if (reply) session.snapshotReceived(reply)
            session.changeCompleted(request, timedOut, !!reply)
            session.poll()
        }
    }
}
