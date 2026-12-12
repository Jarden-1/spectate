import QtQml

QtObject {
    id: flow

    required property var backend
    required property bool gameFocused
    required property bool practiceMode
    required property bool embedded
    required property bool overlayAvailable
    required property bool inRoom
    required property string settingsPage
    required property string skippedVersion

    property string offeredVersion: ""
    property string message: ""
    property string stagedVersion: ""
    property double operationStartedAt: 0
    property bool checking: false
    property bool uninstallPending: false
    property bool manualCheck: false
    property bool autoChecked: false
    property var now: () => Date.now()

    readonly property bool canHideDownload: settingsPage === "update-progress" &&
        operationStartedAt > 0 && !uninstallPending
    readonly property bool canCheckUpdate: !checking && !operationStartedAt && !uninstallPending
    readonly property bool canUninstall: !practiceMode && canCheckUpdate && !stagedVersion.length
    readonly property bool fallbackUpdateAvailable: !overlayAvailable && !!offeredVersion && !checking &&
        !operationStartedAt && offeredVersion !== stagedVersion

    signal updatePromptRequested()
    signal progressPageRequested(string page)
    signal skipVersionRequested(string version)
    signal clearSkipReminderRequested()

    function checkUpdate(manual) {
        if (uninstallPending) return
        if (manual) manualCheck = true
        if (checking) {
            if (manual) message = "正在检查测试版…"
            return
        }
        if (operationStartedAt) {
            manualCheck = false
            return
        }
        checking = true
        if (manual) message = "正在检查测试版…"
        backend.checkTestUpdate()
    }

    function applyFallbackUpdate(skipReminder) {
        if (embedded && fallbackUpdateAvailable) startOfferedUpdate(skipReminder)
    }

    function startOfferedUpdate(skipReminder) {
        if (uninstallPending) return
        if (skipReminder) skipVersionRequested(offeredVersion)
        clearSkipReminderRequested()
        if (settingsPage === "update") progressPageRequested("update-progress")
        operationStartedAt = now() - 1
        if (backend.launchTestUpdater()) {
            message = "正在下载 " + offeredVersion + "…"
        } else {
            operationStartedAt = 0
            message = "更新器无法启动，请稍后重试。"
        }
    }

    function startUninstall() {
        if (!canUninstall) return
        uninstallPending = true
        operationStartedAt = now() - 1
        if (settingsPage === "uninstall") progressPageRequested("uninstall-progress")
        if (backend.launchSpectateUninstaller()) {
            message = "正在准备卸载…"
        } else {
            uninstallPending = false
            operationStartedAt = 0
            message = "无法启动卸载程序，请稍后重试。"
        }
    }

    function finishCheck(result) {
        const manual = manualCheck
        manualCheck = false
        checking = false
        const available = /^available\|(\d+\.\d+\.\d+-dev\.\d+)$/.exec(result)
        offeredVersion = available ? available[1] : ""
        if (!available) {
            if (manual) message = result
            return
        }
        if (offeredVersion === stagedVersion) {
            if (manual) message = stagedVersion + " 已下载，退出游戏后自动应用。"
            return
        }
        if (manual || (offeredVersion !== skippedVersion && !inRoom && settingsPage === "main")) {
            message = "发现新版本 " + offeredVersion
            if (!embedded || overlayAvailable) {
                clearSkipReminderRequested()
                updatePromptRequested()
            }
        }
    }

    function pollStatus() {
        if (!operationStartedAt) return
        const status = backend.testUpdateStatus(operationStartedAt)
        if (!status.length) {
            if (uninstallPending && now() - operationStartedAt > 10000) {
                message = "卸载程序未返回状态，请检查安装目录。"
                uninstallPending = false
                operationStartedAt = 0
            }
            return
        }
        message = status
        if (status.startsWith("正在")) return
        if (uninstallPending) uninstallPending = status.startsWith("已确认卸载")
        const staged = /^(\d+\.\d+\.\d+-dev\.\d+) 已下载/.exec(status)
        if (staged) stagedVersion = staged[1]
        operationStartedAt = 0
    }

    readonly property Timer automaticCheck: Timer {
        interval: 1000
        running: flow.gameFocused && !flow.practiceMode && !flow.autoChecked
        onTriggered: {
            flow.autoChecked = true
            if (!flow.embedded || flow.overlayAvailable) flow.checkUpdate(false)
        }
    }

    readonly property Connections checkResults: Connections {
        target: flow.backend
        function onTestUpdateChecked(result) { flow.finishCheck(result) }
    }

    readonly property Timer progressPoll: Timer {
        interval: 250
        repeat: true
        running: flow.operationStartedAt > 0
        onTriggered: flow.pollStatus()
    }
}
