import QtQuick
import QtTest
import "../../../qml/spectate/annotations/SpectateCardSnapshot.js" as Snapshots

TestCase {
    name: "SpectateWire"

    function test_gameSnapshot() {
        const file = new XMLHttpRequest()
        file.open("GET", Qt.resolvedUrl("../../spectate-wire.json"), false)
        file.send()
        verify(file.responseText.length > 0, "Run with QML_XHR_ALLOW_FILE_READ=1")
        const fixture = JSON.parse(file.responseText)
        const command = { action: "visibleCards", value: JSON.stringify(fixture.snapshot), futureField: true }
        const snapshot = Snapshots.fromCommand(command)
        compare(snapshot.cards[0].lineup[0].cooldown, "4.0")
        compare(snapshot.cards[0].lineup[1].skill, true)
        compare(snapshot.cards[1].name, "羽翼符印")
        command.value = "invalid"
        compare(Snapshots.fromCommand(command), null)
        command.value = '{"frame":1,"cards":[null]}'
        compare(Snapshots.fromCommand(command), null)
    }
}
