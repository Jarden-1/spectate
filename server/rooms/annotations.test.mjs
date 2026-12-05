import assert from 'node:assert/strict';
import { once } from 'node:events';
import test, { after } from 'node:test';
import { createRoomServer } from './index.mjs';

let now = Date.now();
const server = createRoomServer({ clock: () => now });
server.listen(0, '127.0.0.1');
await once(server, 'listening');
const base = `http://127.0.0.1:${server.address().port}`;
after(() => {
    server.closeAllConnections();
    return new Promise(resolve => server.close(resolve));
});

async function request(path, token, method = 'GET', body) {
    const headers = token ? { authorization: `Bearer ${token}` } : {};
    if (body) headers['Content-Type'] = 'application/json';
    const response = await fetch(base + path, { method, headers, body: JSON.stringify(body) });
    return { status: response.status, body: await response.json() };
}

test('room markers wake subscribers, authorize data, and clear revoked markers', async () => {
    const owner = await request('/rooms', null, 'POST', { clientKey: '1'.repeat(32), limit: 4 });
    assert.equal(owner.status, 201);
    const room = '/rooms/' + owner.body.code;
    const guest = await request(room + '/join', null, 'POST', { clientKey: '2'.repeat(32) });
    const hostToken = owner.body.token, guestToken = guest.body.token;
    const hostPeer = 'a'.repeat(64), guestPeer = 'b'.repeat(64);
    assert.equal((await request(room + '/session', hostToken, 'POST', { peer: hostPeer })).status, 200);
    assert.equal((await request(room + '/session', guestToken, 'POST', { peer: guestPeer })).status, 200);
    const path = room + '/annotations';
    const marker = { kind: 'point', frame: 123456, stroke: 1, points: [[.52, .42]] };
    assert.equal((await request(path, null, 'POST', marker)).status, 403);
    assert.equal((await request(path, guestToken, 'POST', { ...marker, points: [[1.2, .42]] })).status, 400);
    assert.equal((await request(path, guestToken, 'POST', { kind: 'policy', enabled: false })).status, 403);
    const start = await request(path, hostToken);
    assert.equal(start.body.selfColor, 0);
    const waiting = request(path + '?since=' + start.body.cursor, hostToken);
    assert.equal((await request(path, guestToken, 'POST', marker)).status, 200);
    const delivery = await waiting;
    assert.equal(delivery.body.events.length, 1);
    assert.equal(delivery.body.events[0].peer, guestPeer);
    assert.equal(delivery.body.events[0].color, 1);
    assert.deepEqual(delivery.body.events[0].points, marker.points);
    const observer = await request(room + '/join', null, 'POST', { clientKey: '3'.repeat(32) });
    assert.equal(observer.status, 200);
    const observerPeer = 'c'.repeat(64);
    assert.equal((await request(room + '/session', observer.body.token, 'POST', { peer: observerPeer })).status, 200);
    const baseline = await request(path, observer.body.token);
    const trail = { kind: 'trail', frame: 123499, stroke: 2, points: [[.35, .38], [.41, .44], [.51, .5]] };
    now += 55;
    assert.equal((await request(path, guestToken, 'POST', trail)).status, 200);
    for (const recipient of [hostToken, observer.body.token]) {
        const received = await request(path + '?since=' + baseline.body.cursor, recipient);
        assert.equal(received.body.events[0].peer, guestPeer);
        assert.deepEqual(received.body.events[0].points, trail.points);
    }
    assert.equal((await request(path, hostToken, 'POST', { kind: 'policy', enabled: false })).status, 200);
    assert.equal((await request(path, guestToken, 'POST', marker)).body.error, 'annotations_disabled');
    const cleared = await request(path, guestToken);
    assert.equal(cleared.body.events.length, 0);
    assert.equal(cleared.body.enabled, false);
    assert.equal((await request(path, hostToken, 'POST', marker)).status, 200);
    const hostDelivery = await request(path + '?since=' + cleared.body.cursor, observer.body.token);
    assert.equal(hostDelivery.body.events[0].peer, hostPeer);
    const cards = { kind: 'cards', frame: 123456, cards: [{ id: 'card_1', name: '卡牌',
        details: '造成30伤害', tier: 2, rect: [.12, .30, .18, .24],
        upgrades: [{ before: '造成', after: '伤害', tiers: [1, 2], values: ['20', '30'] }],
        enchantments: [{ name: '灼热', effect: '燃烧4' }], size: '小型', types: ['工具'], heroes: ['卡诺克'], cooldown: '3.9' }] };
    assert.equal((await request(path, guestToken, 'POST', cards)).status, 403);
    assert.equal((await request(path, hostToken, 'POST', cards)).status, 200);
    const snapshot = await request(path, guestToken);
    assert.equal(snapshot.body.cards.items[0].name, '卡牌');
    assert.deepEqual(snapshot.body.cards.items[0].upgrades, cards.cards[0].upgrades);
    assert.deepEqual(snapshot.body.cards.items[0].enchantments, cards.cards[0].enchantments);
    const pending = request(path + '?since=' + snapshot.body.cursor, guestToken);
    assert.equal((await request(room + '/members/' + guestPeer, hostToken, 'DELETE')).status, 200);
    assert.equal((await pending).status, 403);
    const hostState = await request(path, hostToken);
    const hostWaiting = request(path + '?since=' + hostState.body.cursor, hostToken);
    assert.equal((await request(room, hostToken, 'DELETE')).status, 200);
    assert.equal((await hostWaiting).status, 404);
});

test('room leases expire and the owner can refresh their own lease', async () => {
    const owner = await request('/rooms', null, 'POST', { clientKey: 'a'.repeat(32), limit: 2 });
    const room = '/rooms/' + owner.body.code;
    const peer = '9'.repeat(64);
    assert.equal((await request(room + '/join', null, 'POST', { clientKey: 'b'.repeat(32) })).status, 200);
    assert.equal((await request(room + '/join', null, 'POST', { clientKey: 'c'.repeat(32) })).body.error, 'full');
    now += 30_000;
    assert.equal((await request(room + '/session', owner.body.token, 'POST', { peer })).body.count, 2);
    now += 6_000;
    assert.equal((await request(room + '/session', owner.body.token, 'POST', { peer })).body.count, 1);
    now += 36_000;
    assert.equal((await request(room + '/session', owner.body.token, 'POST', { peer })).status, 404);
});
