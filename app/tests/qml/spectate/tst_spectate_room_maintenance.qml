import QtQuick
import QtTest
import "../../../qml/spectate/settings" as Settings

Item {
    id: fixture
    readonly property string version: "0.3.0-dev.71"
    property real clock: 20000
    property var events: []

    QtObject {
        id: fakeUpdater
        signal testUpdateChecked(string result)
        property int checks: 0
        property int updates: 0
        property int uninstalls: 0
        property bool launchSucceeds: true
        property string status: ""
        property real polledSince: 0

        function checkTestUpdate() { ++checks }
        function launchTestUpdater() { ++updates; return launchSucceeds }
        function launchSpectateUninstaller() { ++uninstalls; return launchSucceeds }
        function testUpdateStatus(since) { polledSince = since; return status }
    }

    Component {
        id: workflow
        Settings.SpectateRoomMaintenance {
            backend: fakeUpdater
            gameFocused: false
            practiceMode: false
            embedded: true
            overlayAvailable: true
            inRoom: false
            settingsPage: "main"
            skippedVersion: ""
            now: () => fixture.clock
            onUpdatePromptRequested: fixture.events.push("prompt")
            onProgressPageRequested: page => fixture.events.push(page)
            onSkipVersionRequested: version => fixture.events.push(version)
            onClearSkipReminderRequested: fixture.events.push("clear reminder")
        }
    }

    TestCase {
        name: "SpectateRoomMaintenance"

        function init() {
            fixture.clock = 20000
            fixture.events = []
            fakeUpdater.checks = 0
            fakeUpdater.updates = 0
            fakeUpdater.uninstalls = 0
            fakeUpdater.launchSucceeds = true
            fakeUpdater.status = ""
            fakeUpdater.polledSince = 0
        }

        function test_manual_check_promotes_pending_check_and_can_offer_skipped_version() {
            const flow = createTemporaryObject(workflow, fixture, { inRoom: true, skippedVersion: version })
            flow.checkUpdate(false)
            flow.checkUpdate(true)
            compare(fakeUpdater.checks, 1)
            compare(flow.message, "正在检查测试版…")
            fakeUpdater.testUpdateChecked("available|" + version)
            compare(flow.offeredVersion, version)
            compare(events, ["clear reminder", "prompt"])
            verify(flow.canCheckUpdate)
        }

        function test_background_check_respects_skipped_version_and_active_room() {
            const flow = createTemporaryObject(workflow, fixture, { skippedVersion: version })
            flow.checkUpdate(false)
            fakeUpdater.testUpdateChecked("available|" + version)
            compare(events, [])
            compare(flow.message, "")
            flow.skippedVersion = ""
            flow.inRoom = true
            flow.checkUpdate(false)
            fakeUpdater.testUpdateChecked("available|" + version)
            compare(events, [])
            flow.checkUpdate(true)
            fakeUpdater.testUpdateChecked("检查服务暂不可用")
            compare(flow.message, "检查服务暂不可用")
            compare(flow.offeredVersion, "")
        }

        function test_focus_triggers_a_single_automatic_check() {
            const flow = createTemporaryObject(workflow, fixture, { practiceMode: true, gameFocused: true })
            verify(!flow.automaticCheck.running)
            flow.practiceMode = false
            tryCompare(fakeUpdater, "checks", 1)
            fakeUpdater.testUpdateChecked("没有新版本")
            flow.gameFocused = false
            flow.gameFocused = true
            verify(!flow.automaticCheck.running)
        }

        function test_update_progress_and_staging_keep_the_original_start_time() {
            const flow = createTemporaryObject(workflow, fixture, { settingsPage: "update" })
            flow.checkUpdate(true)
            fakeUpdater.testUpdateChecked("available|" + version)
            fixture.events = []
            flow.startOfferedUpdate(true)
            compare(fakeUpdater.updates, 1)
            compare(events, [version, "clear reminder", "update-progress"])
            flow.settingsPage = "update-progress"
            verify(flow.canHideDownload)
            flow.settingsPage = "main"
            verify(!flow.canHideDownload)
            verify(!flow.canCheckUpdate)
            compare(flow.operationStartedAt, 19999)
            verify(!flow.canUninstall)
            fakeUpdater.status = "正在下载…"
            flow.pollStatus()
            compare(fakeUpdater.polledSince, 19999)
            compare(flow.operationStartedAt, 19999)
            fakeUpdater.status = version + " 已下载，退出游戏后自动应用。"
            flow.pollStatus()
            compare(flow.stagedVersion, version)
            compare(flow.operationStartedAt, 0)
            verify(!flow.canUninstall)
            flow.checkUpdate(true)
            fakeUpdater.testUpdateChecked("available|" + version)
            compare(flow.message, fakeUpdater.status)
            compare(events.length, 3)
        }

        function test_download_button_resets_after_failure_or_success() {
            for (const status of ["下载失败", version + " 已下载"]) {
                const flow = createTemporaryObject(workflow, fixture, { settingsPage: "update-progress" })
                flow.offeredVersion = version
                flow.startOfferedUpdate(false)
                verify(flow.canHideDownload)
                fakeUpdater.status = status
                flow.pollStatus()
                verify(!flow.canHideDownload)
            }
        }

        function test_fallback_apply_requires_embedded_room_without_overlay() {
            const flow = createTemporaryObject(workflow, fixture)
            flow.checkUpdate(true)
            fakeUpdater.testUpdateChecked("available|" + version)
            fixture.events = []
            flow.applyFallbackUpdate(false)
            compare(fakeUpdater.updates, 0)
            flow.overlayAvailable = false
            flow.embedded = false
            flow.applyFallbackUpdate(false)
            compare(fakeUpdater.updates, 0)
            flow.embedded = true
            verify(flow.fallbackUpdateAvailable)
            fakeUpdater.launchSucceeds = false
            flow.applyFallbackUpdate(false)
            compare(fakeUpdater.updates, 1)
            compare(flow.message, "更新器无法启动，请稍后重试。")
            compare(flow.operationStartedAt, 0)
            compare(events, ["clear reminder"])
        }

        function test_uninstall_launch_failure_timeout_and_confirmation() {
            const flow = createTemporaryObject(workflow, fixture, { settingsPage: "uninstall" })
            fakeUpdater.launchSucceeds = false
            flow.startUninstall()
            verify(flow.canUninstall)
            compare(flow.message, "无法启动卸载程序，请稍后重试。")
            fakeUpdater.launchSucceeds = true
            flow.startUninstall()
            verify(flow.uninstallPending)
            flow.settingsPage = "uninstall-progress"
            verify(!flow.canHideDownload)
            compare(flow.message, "正在准备卸载…")
            flow.startUninstall()
            flow.checkUpdate(true)
            compare(fakeUpdater.uninstalls, 2)
            compare(fakeUpdater.checks, 0)
            fixture.clock = 30000
            flow.pollStatus()
            verify(flow.canUninstall)
            compare(flow.message, "卸载程序未返回状态，请检查安装目录。")
            flow.settingsPage = "uninstall"
            flow.startUninstall()
            fakeUpdater.status = "已确认卸载，将在退出游戏后完成。"
            flow.pollStatus()
            verify(flow.uninstallPending)
            verify(!flow.canUninstall)
            verify(!flow.canCheckUpdate)
            compare(flow.operationStartedAt, 0)
            compare(events, ["uninstall-progress", "uninstall-progress", "uninstall-progress"])
        }
    }
}
