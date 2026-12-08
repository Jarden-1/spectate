import QtQuick

Window {
    required property bool surfaceEnabled
    required property bool drawing
    required property var annotations
    required property var frameNow
    required property point gamePointer

    readonly property alias laserTrailVisible: hostMarks.hasLocalTrail

    id: surface
    objectName: "spectateAnnotation"
    flags: Qt.Window | Qt.FramelessWindowHint | Qt.Tool | Qt.WindowDoesNotAcceptFocus
    color: surface.drawing ? "#01000000" : "transparent"
    visible: surfaceEnabled &&
        (surface.drawing || hostMarks.hasLocalTrail || annotations.visibleMarks.length > 0)
    SpectateMarkLayer {
        id: hostMarks
        anchors.fill: parent
        marks: surface.annotations
        frameNow: surface.frameNow
        drawing: surface.drawing
        nativePointer: true
        cursor: Qt.point(surface.gamePointer.x * width, surface.gamePointer.y * height)
        videoRect: Qt.rect(0, 0, width, height)
    }
}
