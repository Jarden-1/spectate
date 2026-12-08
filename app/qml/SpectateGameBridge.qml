import QtQuick

Timer {
    id: bridge
    required property var channel
    required property var snapshot
    signal commandReceived(var request)

    interval: 100
    repeat: true
    onTriggered: {
        for (const request of bridge.channel.commands())
            bridge.commandReceived(request)
        bridge.channel.publish(JSON.stringify(bridge.snapshot()))
    }
}
