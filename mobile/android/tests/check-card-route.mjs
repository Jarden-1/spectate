// Pass a JSON array of recognizer results from an offline capture probe.
import assert from 'node:assert/strict';
import { once } from 'node:events';
import { mkdtemp, readFile, writeFile, rm } from 'node:fs/promises';
import { spawn } from 'node:child_process';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { createRoomServer } from '../../../server/rooms/index.mjs';

const cards = JSON.parse(await readFile(process.argv[2], 'utf8'));
assert.ok(cards[0]?.details && cards[0]?.rect);
assert.ok(Buffer.byteLength(JSON.stringify({ kind: 'cards', frame: 980, cards })) <= 65536);
const server = createRoomServer();
server.listen(0, '127.0.0.1');
await once(server, 'listening');
const base = 'http://127.0.0.1:' + server.address().port + '/rooms';
const dir = await mkdtemp(join(tmpdir(), 'spectate-card-'));

async function post(url, body, token) {
    const headers = { 'content-type': 'application/json' };
    if (token) headers.authorization = 'Bearer ' + token;
    const response = await fetch(url, { method: 'POST', headers, body: JSON.stringify(body) });
    assert.ok(response.ok);
    return response.json();
}

try {
    const host = await post(base, { clientKey: '1'.repeat(32), limit: 4 });
    const room = base + '/' + host.code;
    const desktop = await post(room + '/join', { clientKey: '2'.repeat(32) });
    const phone = await post(room + '/join', { clientKey: '3'.repeat(32) });
    for (const [i, user] of [host, desktop, phone].entries()) {
        await post(room + '/session', { peer: String(i + 1).repeat(64) }, user.token);
    }
    const script = join(dir, 'tst_route.qml');
    await writeFile(script, `import QtQuick
import QtTest
import "${new URL('../', import.meta.url).href.slice(0, -1)}" as Phone
import "${new URL('../../../app/qml/spectate/annotations/', import.meta.url).href.slice(0, -1)}" as PC

Item {
    width: 800; height: 480
    readonly property string route: "${room}/annotations"
    readonly property var board: ${JSON.stringify(cards)}
    function publish(frame, cards) {
        const xhr = new XMLHttpRequest()
        xhr.open("POST", route)
        xhr.setRequestHeader("Authorization", "Bearer ${host.token}")
        xhr.setRequestHeader("Content-Type", "application/json")
        xhr.send(JSON.stringify({kind: "cards", frame, cards}))
    }
    PC.SpectateMarks {
        id: desktopMarks
        roomUrl: route; token: "${desktop.token}"; receiving: true; hosting: false
        showOthers: true; memberName: () => ""; frameNow: () => 1000
    }
    PC.SpectateMarkLayer {
        id: layer
        anchors.fill: parent
        videoRect: Qt.rect(40, 50, 640, 360)
        drawing: false; marks: desktopMarks; frameNow: desktopMarks.frameNow; canInspect: true
    }
    Phone.WatchTools {
        id: viewer
        width: 640; height: 360; picture: Qt.rect(0, 0, 640, 360)
        annotationsUrl: route; token: "${phone.token}"; drawing: true
        video: QtObject { function submittedCaptureMs() { return 1000 } }
    }
    TestCase {
        name: "AndroidHostCardRoute"
        when: windowShown
        function test_bothViewers() {
            publish(980, board)
            let x, y
            for (const c of board) {
                x = (c.rect[0] + c.rect[2] / 2) * 640
                y = (c.rect[1] + c.rect[3] / 2) * 360
                layer.cursor = Qt.point(x + 40, y + 50)
                tryVerify(() => layer.inspectionNote.visible && layer.inspectedCard?.details === c.details)
                viewer.inspectAt(x, y)
                tryVerify(() => viewer.card?.details === c.details)
            }
            wait(210)
            publish(990, [])
            tryVerify(() => !layer.inspectedCard)
            viewer.inspectAt(x, y)
            compare(viewer.card, null)
        }
    }
}
`);
    const report = join(dir, 'result.txt');
    const runner = spawn('qmltestrunner', ['-platform', 'offscreen', '-input', script, '-import',
        fileURLToPath(new URL('./imports/', import.meta.url)), '-o', report + ',txt']);
    const [code] = await once(runner, 'exit');
    console.log(await readFile(report, 'utf8'));
    assert.equal(code, 0);
} finally {
    server.closeAllConnections();
    server.close();
    await rm(dir, { recursive: true });
}
