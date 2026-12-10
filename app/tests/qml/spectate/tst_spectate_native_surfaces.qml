import QtQuick
import QtQuick.Controls
import QtTest
import "../../../qml/spectate/annotations" as Annotations
import "../../../qml/spectate/overlays" as Overlays

Item {
    id: fixture
    width: 520
    height: 300
    Button { id: firstCommand; text: "打开麦克风" }
    Button { id: nextCommand; text: "关闭摄像头" }
    Annotations.SpectateMarks {
        id: marks
        roomUrl: ""
        token: ""
        receiving: false
        hosting: true
        showOthers: true
        frameNow: () => 100
        memberName: () => ""
    }

    Overlays.SpectateToolbarHint {
        id: hint
        hintEnabled: true
        hoveredCommand: null
        motionEnabled: false
    }

    Overlays.SpectateRoomToast {
        id: toast
        toastEnabled: true
        copied: false
        roomNotice: ""
        gameWidth: 240
        motionEnabled: false
    }

    Annotations.SpectateAnnotationSurface {
        id: surface
        surfaceEnabled: true
        drawing: false
        annotations: marks
        frameNow: () => 100
        gamePointer: Qt.point(0.5, 0.5)
    }

    TestCase {
        name: "SpectateNativeSurfaces"
        when: windowShown

        function test_leaving_or_switching_a_hover_restarts_the_hint_delay() {
            compare(hint.objectName, "spectateToolbarHint")
            hint.hoveredCommand = firstCommand
            verify(!hint.visible)
            tryCompare(hint, "visible", true)
            hint.hoveredCommand = nextCommand
            verify(!hint.visible)
            tryCompare(hint, "visible", true)
            hint.hoveredCommand = null
            verify(!hint.visible)
        }

        function test_copy_feedback_uses_the_native_toast_window() {
            compare(toast.objectName, "spectateCopyToast")
            toast.roomNotice = "一条通知"
            verify(toast.visible)
            verify(toast.width <= toast.gameWidth)
            toast.copied = true
            compare(toast.width, 154)
            toast.toastEnabled = false
            verify(!toast.visible)
        }

        function test_annotation_window_follows_drawing_and_host_visibility() {
            compare(surface.objectName, "spectateAnnotation")
            verify(!surface.visible)
            surface.drawing = true
            verify(surface.visible)
            surface.surfaceEnabled = false
            verify(!surface.visible)
        }

        function test_stream_hint_can_be_closed_or_disabled() {
            const hint = createTemporaryObject(streamHintComponent, fixture)
            verify(hint)
            const dismiss = findChild(hint, "dismissStreamHint")
            const disable = findChild(hint, "disableStreamHint")
            mouseClick(dismiss)
            compare(hint.dismissCount, 1)
            compare(hint.disableCount, 0)
            mouseClick(disable)
            compare(hint.disableCount, 1)
            compare(hint.dismissCount, 1)
        }
    }

    Component {
        id: streamHintComponent
        Overlays.SpectateStreamHint {
            width: 430
            windowTitle: "大巴扎观战直播画面"
            motionEnabled: false
            property int dismissCount: 0
            property int disableCount: 0
            onDismissed: ++dismissCount
            onDisabled: ++disableCount
        }
    }
}
