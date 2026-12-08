import QtQml

QtObject {
    id: validation
    required property string roomApi
    required property string currentName

    readonly property bool rosterPending: state.fromRoster
    readonly property string status: state.message
    property alias createRequest: check.createRequest
    property alias timeoutMs: check.timeoutMs

    signal nameAccepted(string name)
    signal rosterStarted()
    signal rosterFinished(string error)

    function queueDraft(value) {
        if (!rosterPending) check.cancel()
        state.message = ""
        state.draft = value
        debounce.restart()
    }

    function flushDraft() {
        if (debounce.running) submit(state.draft)
    }

    function submit(value, fromRoster = false) {
        debounce.stop()
        const name = value.trim()
        if (!name.length) return
        if (rosterPending && !fromRoster) return
        if (name === currentName) {
            if (fromRoster) rosterFinished("")
            return
        }
        if (check.active && name === state.submittedName && fromRoster === rosterPending) return
        state.submittedName = name
        state.fromRoster = fromRoster
        if (fromRoster) rosterStarted()
        else state.message = "正在保存昵称…"
        check.send("POST", roomApi + "/nicknames/check", "", { name })
    }

    function cancelRosterCheck() {
        if (!rosterPending) return
        check.cancel()
        state.fromRoster = false
    }

    function errorMessage(request) {
        let code = ""
        try { code = JSON.parse(request.responseText).error } catch (_) {}
        if (code === "reserved_nickname") return "这个昵称不可用，请换一个"
        if (code === "invalid_nickname") return "昵称格式无效，请换一个"
        return "昵称校验暂不可用，请重试"
    }

    readonly property QtObject internalState: QtObject {
        id: state
        property string draft: ""
        property string message: ""
        property string submittedName: ""
        property bool fromRoster: false
    }

    readonly property Timer draftTimer: Timer {
        id: debounce
        interval: 350
        onTriggered: validation.submit(state.draft)
    }

    readonly property SpectateRoomRequest operation: SpectateRoomRequest {
        id: check
        onCompleted: (request, timedOut) => {
            const fromRoster = state.fromRoster
            state.fromRoster = false
            const error = timedOut ? "昵称校验超时，请重试"
                                   : request.status === 200 ? "" : validation.errorMessage(request)
            if (!error.length) validation.nameAccepted(state.submittedName)
            if (fromRoster) validation.rosterFinished(error)
            else state.message = error
        }
    }
}
