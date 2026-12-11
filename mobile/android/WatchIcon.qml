import QtQuick
import QtQuick.Controls

Button {
    id: control
    required property string symbol
    property bool selected: false
    property string tabSide: ""
    readonly property real tabWidth: 27
    readonly property real tabCenter: tabSide === "left" ? (tabWidth - width) / 2
                                    : tabSide === "right" ? (width - tabWidth) / 2 : 0
    readonly property color ink: !enabled ? "#8fa49c" : selected ? "#102b24" : "#edf6f1"
    implicitWidth: 46
    implicitHeight: 46
    padding: 0
    Accessible.name: text

    background: Rectangle {
        width: control.tabSide ? control.tabWidth : control.width
        height: control.height
        x: control.tabSide === "right" ? control.width - width : 0
        radius: width / 2
        color: control.selected ? "#9ce4cf" : control.down ? "#f23e534d" : "#db172623"
        border.color: control.visualFocus ? "#b1efdc" : "#797b9189"
        border.width: control.visualFocus ? 2 : 1
    }

    contentItem: Item {
        Canvas {
            id: glyph
            anchors.centerIn: parent
            anchors.horizontalCenterOffset: control.tabCenter
            width: 24
            height: 24
            onPaint: {
                const c = getContext("2d")
                c.clearRect(0, 0, 24, 24)
                c.strokeStyle = control.ink
                c.fillStyle = control.ink
                c.lineWidth = 1.7
                c.lineCap = "round"
                c.lineJoin = "round"
                c.beginPath()
                switch (control.symbol) {
                case "menu":
                    for (const x of [5, 12, 19]) {
                        c.moveTo(x + 1.4, 12)
                        c.arc(x, 12, 1.4, 0, Math.PI * 2)
                    }
                    c.fill()
                    return
                case "laser":
                    c.moveTo(4, 19); c.lineTo(15, 8); c.lineTo(18, 11); c.lineTo(7, 22); c.closePath()
                    c.moveTo(16, 5); c.lineTo(16, 2)
                    c.moveTo(19, 6); c.lineTo(22, 3)
                    c.moveTo(20, 9); c.lineTo(23, 9)
                    break
                case "mic":
                case "mic-off":
                    c.moveTo(9, 11); c.lineTo(9, 6); c.arc(12, 6, 3, Math.PI, Math.PI * 2)
                    c.lineTo(15, 11); c.arc(12, 11, 3, 0, Math.PI)
                    c.moveTo(6, 11); c.arc(12, 11, 6, Math.PI, 0, true)
                    c.moveTo(12, 17); c.lineTo(12, 21)
                    c.moveTo(9, 21); c.lineTo(15, 21)
                    if (control.symbol === "mic-off") { c.moveTo(3, 3); c.lineTo(21, 21) }
                    break
                case "camera":
                case "camera-off":
                    c.rect(3, 6, 12, 12)
                    c.moveTo(15, 10); c.lineTo(21, 7); c.lineTo(21, 17); c.lineTo(15, 14)
                    if (control.symbol === "camera-off") { c.moveTo(3, 3); c.lineTo(21, 21) }
                    break
                case "fit":
                    c.moveTo(3, 8); c.lineTo(3, 3); c.lineTo(8, 3)
                    c.moveTo(16, 3); c.lineTo(21, 3); c.lineTo(21, 8)
                    c.moveTo(21, 16); c.lineTo(21, 21); c.lineTo(16, 21)
                    c.moveTo(8, 21); c.lineTo(3, 21); c.lineTo(3, 16)
                    c.rect(7, 9, 10, 6)
                    break
                case "people":
                    c.arc(10, 7, 3, 0, Math.PI * 2)
                    c.moveTo(4, 20); c.lineTo(4, 17); c.quadraticCurveTo(4, 13, 10, 13)
                    c.quadraticCurveTo(16, 13, 16, 17); c.lineTo(16, 20)
                    c.moveTo(17, 5); c.quadraticCurveTo(23, 6, 18, 10)
                    c.moveTo(18, 13); c.quadraticCurveTo(22, 14, 22, 19)
                    break
                }
                c.stroke()
            }
        }
        Connections {
            target: control
            function onInkChanged() { glyph.requestPaint() }
            function onSymbolChanged() { glyph.requestPaint() }
        }
    }
}
