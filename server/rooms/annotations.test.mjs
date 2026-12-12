import assert from 'node:assert/strict';
import { once } from 'node:events';
import { readFile } from 'node:fs/promises';
import test, { after } from 'node:test';
import { createRoomServer } from './index.mjs';

// The injected clock differs from the wall clock so a waiter cannot use either
// interchangeably when it calculates marker age.
let now = Date.UTC(2024, 0, 1);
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

test('IPv6 media address supplements the same legacy link for hosts and viewers', async () => {
    const dual = createRoomServer({ mediaEndpoint: '127.0.0.1:7700', mediaIpv6Endpoint: '[::1]:7700' });
    dual.listen(0, '127.0.0.1');
    await once(dual, 'listening');
    try {
        const url = "http://127.0.0.1:" + dual.address().port + "/rooms";
        const post = async (path, body) => fetch(path, { method: 'POST',
            headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body) });
        const created = await post(url, { clientKey: '1'.repeat(32), limit: 4 });
        assert.equal(created.status, 201);
        const host = await created.json();
        assert.match(host.link, /\?via=127\.0\.0\.1:7700$/);
        assert.equal(host.dualStackLink, host.link + '&via=[::1]:7700');
        const joined = await post(url + '/' + host.code + '/join', { clientKey: '2'.repeat(32) });
        assert.equal(joined.status, 200);
        const guest = await joined.json();
        assert.equal(guest.link, host.link);
        assert.equal(guest.dualStackLink, host.dualStackLink);
        assert.throws(() => createRoomServer({
            mediaEndpoint: '127.0.0.1:7700', mediaIpv6Endpoint: '[::1]:7701'
        }), /same server and port/);
    } finally {
        dual.closeAllConnections();
        await new Promise(resolve => dual.close(resolve));
    }
});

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
    assert.equal((await request(path, guestToken, 'POST', { kind: 'policy', enabled: false })).status, 400);
    const start = await request(path, hostToken);
    assert.equal(start.body.selfColor, 0);
    const enteredServer = once(server, 'request');
    const waiting = request(path + '?since=' + start.body.cursor, hostToken);
    await enteredServer;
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
    assert.equal((await request(path, hostToken, 'POST', { kind: 'policy', enabled: false })).status, 400);
    now += 55;
    assert.equal((await request(path, guestToken, 'POST', marker)).status, 200);
    const beforeHost = await request(path, guestToken);
    assert.equal(beforeHost.body.enabled, true);
    assert.ok(beforeHost.body.events.some(event => event.peer === guestPeer));
    assert.equal((await request(path, hostToken, 'POST', marker)).status, 200);
    const hostDelivery = await request(path + '?since=' + beforeHost.body.cursor, observer.body.token);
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

test('jittered trails survive, sustained excess remains limited per member', async () => {
    const owner = await request('/rooms', null, 'POST', { clientKey: '4'.repeat(32), limit: 4 });
    const room = '/rooms/' + owner.body.code;
    const guest = await request(room + '/join', null, 'POST', { clientKey: '5'.repeat(32) });
    for (const [token, peer] of [[owner.body.token, 'a'], [guest.body.token, 'b']])
        assert.equal((await request(room + '/session', token, 'POST', { peer: peer.repeat(64) })).status, 200);
    const path = room + '/annotations';
    const trail = { kind: 'trail', frame: 123499, stroke: 2, points: [[.35, .38], [.41, .44]] };
    const post = async (token = guest.body.token) => (await request(path, token, 'POST', trail)).status;
    const start = now;
    for (const offset of [0, 80, 360, 361, 362, 400, 480, 560]) {
        now = start + offset;
        assert.equal(await post(), 200);
    }
    const received = await request(path, owner.body.token);
    assert.equal(received.body.events.length, 8);
    now += 1000;
    for (let i = 0; i < 4; ++i) assert.equal(await post(), 200);
    assert.equal(await post(), 429);
    assert.equal(await post(owner.body.token), 200);
    now += 47;
    assert.equal(await post(), 429);
    now += 1;
    assert.equal(await post(), 200);
    assert.equal(await post(), 429);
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

test('room capacity includes the owner, and only the owner can change it', async () => {
    const owner = await request('/rooms', null, 'POST', { clientKey: '1'.repeat(32), limit: 4 });
    const room = '/rooms/' + owner.body.code;
    const guest = await request(room + '/join', null, 'POST', { clientKey: '2'.repeat(32) });
    assert.equal((await request(room + '/join', null, 'POST', { clientKey: '2'.repeat(32) })).body.error, 'already_joined');
    assert.equal((await request(room, guest.body.token, 'POST', { limit: 3 })).body.error, 'owner_required');
    assert.equal((await request(room, owner.body.token, 'POST', { limit: 5 })).body.error, 'invalid_limit');
    assert.equal((await request(room, owner.body.token, 'POST', { limit: 2 })).body.limit, 2);
    assert.equal((await request(room + '/join', null, 'POST', { clientKey: '3'.repeat(32) })).body.error, 'full');
    assert.equal((await request(room + '/session', guest.body.token, 'DELETE')).body.count, 1);
    assert.equal((await request(room + '/join', null, 'POST', { clientKey: '2'.repeat(32) })).status, 200);
});

test('an unbound join can be retried only with the same attempt before its lease expires', async () => {
    const owner = await request('/rooms', null, 'POST', { clientKey: '1'.repeat(32), limit: 3 });
    const room = '/rooms/' + owner.body.code;
    const path = room + '/join';
    const body = { clientKey: '2'.repeat(32), joinAttempt: 'd'.repeat(32) };
    const join = (details = body) => request(path, null, 'POST', details);
    const first = await join();
    assert.equal(first.status, 200);
    assert.equal((await join({ clientKey: body.clientKey })).status, 409);
    assert.equal((await join({ ...body, joinAttempt: 'e'.repeat(32) })).status, 409);

    const replay = await join();
    assert.equal(replay.status, 200);
    assert.deepEqual(replay.body, first.body);
    const peer = 'b'.repeat(64);
    assert.equal((await request(room + '/session', replay.body.token, 'POST', { peer })).status, 200);
    assert.equal((await join()).status, 409);
    assert.equal((await request(room + '/members/' + peer, owner.body.token, 'DELETE')).status, 200);
    assert.equal((await join()).status, 403);

    const pending = { clientKey: '3'.repeat(32), joinAttempt: 'd'.repeat(32) };
    const expired = await join(pending);
    now += 30_000;
    await request(room + '/session', owner.body.token, 'POST', { peer: 'a'.repeat(64) });
    assert.equal((await join(pending)).body.token, expired.body.token);
    now += 6_000;
    const fresh = await join(pending);
    assert.equal(fresh.status, 200);
    assert.notEqual(fresh.body.token, expired.body.token);
    assert.equal(fresh.body.count, 2);
    await request(room, owner.body.token, 'DELETE');
});

test('kicking blocks reentry and keeps the remaining member active until the owner closes', async () => {
    const owner = await request('/rooms', null, 'POST', { clientKey: '1'.repeat(32), limit: 4 });
    const room = '/rooms/' + owner.body.code;
    const guestKey = '2'.repeat(32), guestPeer = 'b'.repeat(64), observerPeer = 'c'.repeat(64);
    const guest = await request(room + '/join', null, 'POST', { clientKey: guestKey });
    const observer = await request(room + '/join', null, 'POST', { clientKey: '3'.repeat(32) });
    assert.equal((await request(room + '/session', guest.body.token, 'POST', { peer: guestPeer })).status, 200);
    assert.equal((await request(room + '/session', observer.body.token, 'POST', { peer: guestPeer })).body.error, 'peer_conflict');
    assert.equal((await request(room + '/members/' + guestPeer, observer.body.token, 'DELETE')).body.error, 'owner_required');
    assert.equal((await request(room + '/members/' + guestPeer, owner.body.token, 'DELETE')).body.count, 2);
    assert.equal((await request(room + '/join', null, 'POST', { clientKey: guestKey })).body.error, 'removed');
    assert.equal((await request(room + '/session', observer.body.token, 'POST', { peer: observerPeer })).body.count, 2);
    assert.equal((await request(room, owner.body.token, 'DELETE')).status, 200);
    assert.equal((await request(room + '/session', observer.body.token, 'POST', { peer: observerPeer })).status, 404);
});

test('the shared Qt/Unity fixture survives HTTP transport and the UTF-8 ceiling applies', async () => {
    const { snapshot } = JSON.parse(await readFile(new URL('../../app/tests/spectate-wire.json', import.meta.url), 'utf8'));
    const owner = await request('/rooms', null, 'POST', { clientKey: '1'.repeat(32), limit: 4 });
    const room = '/rooms/' + owner.body.code;
    const guest = await request(room + '/join', null, 'POST', { clientKey: '2'.repeat(32) });
    const path = room + '/annotations';
    const marker = { kind: 'cards', ...snapshot };
    assert.equal((await request(room + '/session', owner.body.token, 'POST', { peer: 'a'.repeat(64) })).status, 200);
    assert.equal((await request(room + '/session', guest.body.token, 'POST', { peer: 'b'.repeat(64) })).status, 200);
    assert.equal((await request(path, owner.body.token, 'POST', { ...marker, futureField: '中'.repeat(22_000) })).status, 400);
    assert.equal((await request(path, owner.body.token, 'POST', marker)).status, 200);
    const delivered = (await request(path, guest.body.token)).body.cards.items;
    assert.equal(delivered[0].loot, 1);
    assert.equal(delivered[0].lineup[0].cooldown, '4.0');
    assert.equal(delivered[0].lineup[1].skill, true);
    assert.equal(delivered[0].futureField, 'ignored');
    assert.equal(delivered[1].name, '羽翼符印');
});

test('room nicknames are shared, owner-scoped, and cleared by the member or by leaving', async () => {
    const created = await request('/rooms', null, 'POST', { clientKey: '1'.repeat(32), limit: 4 });
    const room = '/rooms/' + created.body.code;
    const guest = await request(room + '/join', null, 'POST', { clientKey: '2'.repeat(32) });
    const other = await request(room + '/join', null, 'POST', { clientKey: '3'.repeat(32) });
    const hostToken = created.body.token, guestToken = guest.body.token, otherToken = other.body.token;
    const hostPeer = 'a'.repeat(64), guestPeer = 'b'.repeat(64), otherPeer = 'c'.repeat(64);
    for (const [token, peer] of [[hostToken, hostPeer], [guestToken, guestPeer], [otherToken, otherPeer]])
        assert.deepEqual((await request(room + '/session', token, 'POST', { peer })).body.nicknames, {});

    const nickname = room + '/members/' + guestPeer + '/nickname';
    assert.equal((await request(nickname, null, 'POST', { name: '未登录' })).status, 403);
    assert.equal((await request(nickname, otherToken, 'POST', { name: '对方' })).status, 403);
    assert.equal((await request(room + '/members/' + 'd'.repeat(64) + '/nickname',
        hostToken, 'POST', { name: '离开' })).status, 404);
    for (const name of ['', 'a'.repeat(33), 'a\nb']) {
        assert.equal((await request(nickname, hostToken, 'POST', { name })).status, 400);
    }

    const changed = await request(nickname, hostToken, 'POST', { name: '  房内昵称  ' });
    assert.equal(changed.status, 200);
    assert.deepEqual(changed.body.nicknames, { [guestPeer]: '房内昵称' });
    assert.deepEqual((await request(room + '/session', otherToken, 'POST', { peer: otherPeer })).body.nicknames,
        changed.body.nicknames);
    assert.equal((await request(nickname, otherToken, 'POST', { name: null })).status, 403);
    const disallowed = await request(nickname, guestToken, 'POST', { name: '習 書 記' });
    assert.deepEqual(disallowed, { status: 400, body: { error: 'reserved_nickname' } });
    assert.equal((await request(room + '/session', hostToken, 'POST', { peer: hostPeer }))
        .body.nicknames[guestPeer], '房内昵称');
    assert.equal((await request(nickname, hostToken, 'POST', { name: '习·书记' })).body.error,
        'reserved_nickname');
    const reset = await request(nickname, guestToken, 'POST', { name: '永久昵称' });
    assert.equal(reset.status, 200);
    assert.deepEqual(reset.body.nicknames, {});

    assert.equal((await request(nickname, hostToken, 'POST', { name: '再次命名' })).status, 200);
    assert.equal((await request(room + '/session', guestToken, 'DELETE')).status, 200);
    assert.deepEqual((await request(room + '/session', hostToken, 'POST', { peer: hostPeer })).body.nicknames, {});
    assert.equal((await request(room, hostToken, 'DELETE')).status, 200);
});

test('personal nickname checks only reserve the requested name and reject invalid input', async () => {
    const route = '/nicknames/check';
    for (const name of ['习书记', '習書記', '习 書·记', '习\u200b书记'])
        assert.equal((await request(route, null, 'POST', { name })).body.error, 'reserved_nickname');
    for (const name of ['小明', '管理员', '李强', '学习书记读书会', '观众 🐱'])
        assert.deepEqual(await request(route, null, 'POST', { name }), { status: 200, body: { ok: true } });
    for (const name of ['', ' ', 'x'.repeat(33), '朋\u202e友'])
        assert.equal((await request(route, null, 'POST', { name })).body.error, 'invalid_nickname');
});
