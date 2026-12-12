import QtQuick
Item {
    property bool upscaleClarity: false
    function submittedFrames() { return 0 }
    property size pictureSize: Qt.size(1280, 720)
    function submittedCaptureMs() { return 1000 }
}
