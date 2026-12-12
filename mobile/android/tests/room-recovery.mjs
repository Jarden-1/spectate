import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { once } from 'node:events';
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { basename, join } from 'node:path';
import { createRoomServer } from '../../../server/rooms/index.mjs';

const dir = await mkdtemp(join(tmpdir(), 'host-recovery-'));
const server = createRoomServer();
const posts = [];
server.on('request', (req, res) => {
    if (!req.url.endsWith('/annotations')) return;
    const chunks = [];
    req.on('data', chunk => chunks.push(chunk));
    res.on('finish', () => posts.push([res.statusCode, JSON.parse(Buffer.concat(chunks).toString('utf8'))]));
});
server.listen(0, '127.0.0.1');
await once(server, 'listening');
const url = 'http://127.0.0.1:' + server.address().port;
async function run(step) {
    const child = spawn(process.argv[2], [url, dir, basename(dir), step],
                        { stdio: ['ignore', 'pipe', 'inherit'] });
    let output = '';
    child.stdout.on('data', chunk => { output += chunk; });
    assert.equal((await once(child, 'close'))[0], 0, step);
    return output.trim();
}
try {
    const code = await run('create');
    assert.match(code, /^[A-Z2-9]{8}$/);
    assert.equal(await run('resume'), code);
    assert.deepEqual(posts.map(([status, packet]) => [status, packet.frame]), [[200, 980], [200, 1000]]);
    assert.equal(posts[1][1].cards[0].details, '出售探险券');
    assert.equal(await run('closed'), '');
} finally {
    server.closeAllConnections();
    server.close();
    await rm(dir, { recursive: true, force: true });
}
