import QtQuick
import QtQuick.Shapes

Item {
    id: plate
    property color faceLight: "#46301e"
    property color faceDark: "#241710"
    property bool motionEnabled: true
    property bool lit: false
    property bool enamel: false
    property bool pressed: false
    property bool warmHover: false
    property real corner: 7
    property bool flushTop: false
    property bool flushBottom: false
    property bool flushRight: false
    property bool flushLeft: false
    function outline(inset) {
        const left = flushLeft ? 0 : inset
        const top = flushTop ? 0 : inset
        const right = Math.max(left, flushRight ? width : width - inset)
        const bottom = Math.max(top, flushBottom ? height : height - inset)
        const cut = Math.max(0, Math.min(corner, width / 2, height / 2) - inset)
        const tl = flushTop || flushLeft ? 0 : cut
        const tr = flushTop || flushRight ? 0 : cut
        const bl = flushLeft || flushBottom ? 0 : cut
        const br = flushRight || flushBottom ? 0 : cut
        return `M ${left + tl},${top} L ${right - tr},${top} ${right},${top + tr} `
            + `${right},${bottom - br} ${right - br},${bottom} ${left + bl},${bottom} `
            + `${left},${bottom - bl} ${left},${top + tl} Z`
    }
    Shape {
        anchors.fill: parent
        ShapePath {
            strokeWidth: -1
            fillRule: ShapePath.OddEvenFill
            fillGradient: LinearGradient {
                y2: plate.height
                GradientStop { position: 0; color: plate.lit ? "#fff1bb" : "#e8bb70" }
                GradientStop { position: .20; color: plate.lit ? "#e2ad5f" : "#af793b" }
                GradientStop { position: .57; color: "#845125" }
                GradientStop { position: .81; color: "#ae7131" }
                GradientStop { position: 1; color: plate.lit ? "#f8d695" : "#d6a057" }
            }
            PathSvg { path: plate.outline(0) + " " + plate.outline(2) }
        }
        ShapePath {
            strokeWidth: -1
            fillGradient: LinearGradient {
                y1: 2
                y2: plate.height - 2
                GradientStop { position: 0; color: plate.enamel ? "#0b1725" : plate.faceLight }
                GradientStop { position: 1; color: plate.enamel ? "#061826" : plate.faceDark }
            }
            PathSvg { path: plate.outline(2) }
        }
    }
    Shape {
        anchors.fill: parent
        visible: plate.enamel
        ShapePath {
            strokeWidth: -1
            fillGradient: LinearGradient {
                y1: 4
                y2: plate.height - 4
                GradientStop { position: 0; color: plate.lit ? "#8deaff" : "#60c5ee" }
                GradientStop { position: .12; color: plate.pressed ? "#195887" : "#2787c6" }
                GradientStop { position: .48; color: plate.lit ? "#195d9b" : "#164e83" }
                GradientStop { position: .74; color: plate.pressed ? "#185180" : "#1b76b2" }
                GradientStop { position: .94; color: plate.lit ? "#63ecf8" : "#3bb9da" }
                GradientStop { position: 1; color: "#74deec" }
            }
            PathSvg { path: plate.outline(4) }
        }
    }
    BorderImage {
        anchors.fill: parent
        anchors.margins: 3
        source: Qt.resolvedUrl("../../art/hover-metal.png")
        border { left: 14; right: 14; top: 14; bottom: 14 }
        horizontalTileMode: BorderImage.Repeat
        verticalTileMode: BorderImage.Repeat
        opacity: plate.warmHover ? 1 : 0
        visible: opacity > 0
        Behavior on opacity {
            enabled: plate.motionEnabled
            NumberAnimation { duration: 100; easing.type: Easing.OutQuad }
        }
    }
}
