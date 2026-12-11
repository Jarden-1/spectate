import QtQml

QtObject {
    id: operation
    property int timeoutMs: 5000
    property var createRequest: () => new XMLHttpRequest()
    property var active: null
    signal completed(var request, bool timedOut)

    property Timer deadline: Timer {
        interval: operation.timeoutMs
        onTriggered: {
            const request = operation.active
            operation.cancel()
            operation.completed(request, true)
        }
    }

    function cancel() {
        const request = active
        active = null
        deadline.stop()
        if (request) request.abort()
    }

    function send(method, url, token, body) {
        cancel()
        const request = createRequest()
        request.open(method, url)
        if (token) request.setRequestHeader("Authorization", "Bearer " + token)
        if (body !== undefined) request.setRequestHeader("Content-Type", "application/json")
        active = request
        request.onreadystatechange = function() {
            if (request.readyState !== XMLHttpRequest.DONE || operation.active !== request) return
            operation.active = null
            operation.deadline.stop()
            operation.completed(request, false)
        }
        deadline.restart()
        if (body === undefined) request.send()
        else request.send(JSON.stringify(body))
    }

    function snapshot(request) {
        try {
            const reply = JSON.parse(request.responseText)
            if (!Number.isInteger(reply.limit) || reply.limit < 1 || reply.limit > 4 ||
                !Number.isInteger(reply.count) || reply.count < 1 || reply.count > 4 ||
                !Array.isArray(reply.peers) || reply.peers.length > reply.count ||
                reply.peers.some(peer => typeof peer !== "string" || !/^[a-f0-9]{64}$/.test(peer)))
                return null
            return reply
        } catch (error) {
            return null
        }
    }
}
