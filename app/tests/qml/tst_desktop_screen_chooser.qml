import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml/desktop" as Desktop

Item {
    id: fixture
    width: 620
    height: 460
    visible: true

    Desktop.DesktopScreenChooser {
        id: chooser
        width: 480
        screens: []
        onChoiceSubmitted: screens = []
    }
    SignalSpy { id: answers; target: chooser; signalName: "choiceSubmitted" }
    Component {
        id: glyphComponent
        Desktop.DesktopGlyph { glyph: "paperclip" }
    }

    TestCase {
        name: "DesktopScreenChooser"
        when: windowShown

        function init() {
            answers.clear()
        }

        function test_glyph_resolves_from_a_different_directory() {
            const glyph = createTemporaryObject(glyphComponent, fixture)
            verify(glyph)
            compare(glyph.source.toString(), Qt.resolvedUrl("../../qml/icons/paperclip.svg").toString())
        }

        function test_selectsPrimaryAndAnswersOnce() {
            chooser.screens = [
                { name: "Left", window: false, program: "", x: -1280, y: 0, width: 1280, height: 800, primary: false },
                { name: "Primary", window: false, program: "", x: 0, y: 0, width: 1920, height: 1080, primary: true }
            ]
            tryCompare(chooser, "opened", true)
            compare(chooser.chosen, 1)
            compare(chooser.extentWidth, 3200)
            chooser.accept()
            tryCompare(chooser, "opened", false)
            compare(answers.count, 1)
            compare(answers.signalArguments[0][0], 1)
        }

        function test_cancelAndWithdrawnRequests() {
            const windows = [
                { name: "Window", window: true, program: "Test", x: 0, y: 0, width: 720, height: 480, primary: false }
            ]
            chooser.screens = windows
            tryCompare(chooser, "opened", true)
            compare(chooser.chosen, 0)
            chooser.reject()
            tryCompare(answers, "count", 1)
            compare(answers.signalArguments[0][0], -1)

            chooser.screens = windows
            tryCompare(chooser, "opened", true)
            chooser.screens = []
            tryCompare(chooser, "opened", false)
            compare(answers.count, 1)
        }
    }
}
