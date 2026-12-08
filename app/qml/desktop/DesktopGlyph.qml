import QtQuick
import QtQuick.Controls.Material
import QtQuick.Controls.impl

IconImage {
    /// Its name in icons/ (IconImage's own name is a theme's).
    property string glyph
    source: glyph.length > 0 ? Qt.resolvedUrl("../icons/" + glyph + ".svg") : ""
    sourceSize: Qt.size(16, 16)
    color: Material.foreground
    opacity: 0.8
}
