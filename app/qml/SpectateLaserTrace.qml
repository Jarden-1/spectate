import QtQuick
import QtQuick.Shapes

Shape {
    id: trace
    required property var points
    required property color ink
    readonly property string route: points.length > 1
        ? "M " + points.map(p => `${(p[0] * width).toFixed(1)},${(p[1] * height).toFixed(1)}`).join(" L ") : ""
    preferredRendererType: Shape.CurveRenderer
    ShapePath {
        strokeWidth: 11
        strokeColor: Qt.alpha(trace.ink, .16)
        fillColor: "transparent"
        capStyle: ShapePath.RoundCap
        joinStyle: ShapePath.RoundJoin
        PathSvg { path: trace.route }
    }
    ShapePath {
        strokeWidth: 5.5
        strokeColor: Qt.alpha(trace.ink, .72)
        fillColor: "transparent"
        capStyle: ShapePath.RoundCap
        joinStyle: ShapePath.RoundJoin
        PathSvg { path: trace.route }
    }
    ShapePath {
        strokeWidth: 1.8
        strokeColor: Qt.tint(trace.ink, "#70ffffff")
        fillColor: "transparent"
        capStyle: ShapePath.RoundCap
        joinStyle: ShapePath.RoundJoin
        PathSvg { path: trace.route }
    }
}
