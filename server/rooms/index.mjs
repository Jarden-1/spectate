import { randomBytes, randomInt } from 'node:crypto';
import { createServer } from 'node:http';
import { isIPv4, isIPv6 } from 'node:net';
import { pathToFileURL } from 'node:url';
import { annotationState, annotations, clearAnnotations, closeAnnotations } from './annotations.mjs';

const alphabet = '23456789ABCDEFGHJKLMNPQRSTUVWXYZ';
const maxRooms = 256;
const maxPeople = 4;
const roomLifetimeMs = 12 * 60 * 60 * 1000;
const memberLeaseMs = 35_000;

function reply(response, status, data) {
    response.writeHead(status, {
        'Content-Type': 'application/json; charset=utf-8',
        'Cache-Control': 'no-store',
    });
    response.end(JSON.stringify(data));
}

async function readBody(request, limit = 4096) {
    const parts = [];
    let total = 0;
    for await (const part of request) {
        total += part.length;
        if (total > limit) return null;
        parts.push(part);
    }
    if (total === 0) return {};
    const body = JSON.parse(Buffer.concat(parts).toString('utf8'));
    return body && typeof body === 'object' && !Array.isArray(body) ? body : null;
}

function nicknameError(value) {
    if (typeof value !== 'string' || !value.trim() || value.trim().length > 32 ||
        /[\p{Cc}\p{Zl}\p{Zp}\p{Bidi_Control}]/u.test(value)) return 'invalid_nickname';
    const key = value.normalize('NFKC').replace(/[\p{White_Space}\p{Punctuation}\p{Default_Ignorable_Code_Point}]/gu, '');
    if (key.replaceAll('習', '习').replaceAll('書', '书').replaceAll('記', '记') === '习书记')
        return 'reserved_nickname';
    return '';
}

function validLimit(limit) {
    return Number.isInteger(limit) && limit >= 1 && limit <= maxPeople;
}

function validClient(key) {
    return typeof key === 'string' && /^[a-f0-9]{32}$/.test(key);
}

function validPeer(peer) {
    return typeof peer === 'string' && /^[a-f0-9]{64}$/.test(peer);
}

function cleanup(rooms, now) {
    for (const [code, room] of rooms) {
        if (room.expiresAt <= now || room.owner.expiresAt <= now) {
            closeAnnotations(room.annotations);
            rooms.delete(code);
            continue;
        }
        for (const [key, member] of room.members) {
            if (member.expiresAt <= now) {
                room.members.delete(key);
                room.annotations.waiters.get(key)?.(403);
                clearAnnotations(room.annotations, member.peer);
            }
        }
    }
}

function snapshot(room) {
    const connected = [room.owner, ...room.members.values()].filter(member => member.peer);
    return {
        limit: room.limit,
        count: room.members.size + 1,
        peers: connected.map(member => member.peer),
        nicknames: Object.fromEntries(connected.filter(member => member.nickname)
            .map(member => [member.peer, member.nickname])),
    };
}

function newMember(key, now, color = 0) {
    return { key, token: randomBytes(32).toString('base64url'), expiresAt: now + memberLeaseMs, peer: '', color };
}

function invite(room) {
    return room.dualStackLink ? { link: room.link, dualStackLink: room.dualStackLink } : { link: room.link };
}

function createRoom(body, response, now, rooms, mediaEndpoint, mediaIpv6Endpoint) {
    if (!validClient(body.clientKey)) return reply(response, 426, { error: 'update' });
    if (!validLimit(body.limit)) return reply(response, 400, { error: 'invalid_limit' });
    if (rooms.size >= maxRooms) return reply(response, 503, { error: 'unavailable' });
    let code;
    do {
        code = Array.from({ length: 8 }, () => alphabet[randomInt(alphabet.length)]).join('');
    } while (rooms.has(code));
    const secret = randomBytes(16).toString('base64url');
    const owner = newMember(body.clientKey, now);
    const room = {
        link: `rats://r/${secret}?via=${mediaEndpoint}`,
        owner,
        limit: body.limit,
        members: new Map(),
        removed: new Set(),
        annotations: annotationState(),
        expiresAt: now + roomLifetimeMs,
    };
    if (mediaIpv6Endpoint) room.dualStackLink = `${room.link}&via=${mediaIpv6Endpoint}`;
    rooms.set(code, room);
    return reply(response, 201, { code, ...invite(room), token: owner.token, ...snapshot(room) });
}

function joinRoom(room, body, response, now) {
    const key = body.clientKey;
    const attempt = body.joinAttempt;
    if (!validClient(key)) return reply(response, 400, { error: 'invalid_client' });
    if (attempt !== undefined && !validClient(attempt))
        return reply(response, 400, { error: 'invalid_attempt' });
    if (room.removed.has(key)) return reply(response, 403, { error: 'removed' });
    if (room.owner.key === key) return reply(response, 409, { error: 'already_joined' });
    const existing = room.members.get(key);
    if (existing) {
        if (!existing.peer && attempt && attempt === existing.joinAttempt)
            return reply(response, 200, { ...invite(room), token: existing.token, ...snapshot(room) });
        return reply(response, 409, { error: 'already_joined' });
    }
    if (room.members.size + 1 >= room.limit) return reply(response, 409, { error: 'full' });
    const usedColors = new Set([...room.members.values()].map(entry => entry.color));
    const member = newMember(key, now, [1, 2, 3].find(color => !usedColors.has(color)));
    member.joinAttempt = attempt;
    room.members.set(key, member);
    return reply(response, 200, { ...invite(room), token: member.token, ...snapshot(room) });
}

async function handle(request, response, rooms, mediaEndpoint, mediaIpv6Endpoint, clock) {
    const method = request.method;
    const url = new URL(request.url, 'http://localhost');
    const body = method === 'POST' ? await readBody(request, url.pathname.endsWith('/annotations') ? 64 * 1024 : 4096) : {};
    if (!body) return reply(response, 400, { error: 'invalid_request' });
    const now = clock();
    cleanup(rooms, now);
    if (method === 'GET' && request.url === '/health') return reply(response, 200, { status: 'ok' });
    if (method === 'POST' && url.pathname === '/nicknames/check') {
        const error = nicknameError(body.name);
        return error ? reply(response, 400, { error }) : reply(response, 200, { ok: true });
    }
    if (method === 'POST' && request.url === '/rooms')
        return createRoom(body, response, now, rooms, mediaEndpoint, mediaIpv6Endpoint);

    const path = /^\/rooms\/([23456789ABCDEFGHJKLMNPQRSTUVWXYZ]{8})(?:\/(join|session|annotations|members\/[a-f0-9]{64}(?:\/nickname)?))?$/.exec(url.pathname);
    const room = path && rooms.get(path[1]);
    if (!room) return reply(response, 404, { error: 'not_found' });
    const action = path[2];
    if (action === 'join' && method === 'POST') return joinRoom(room, body, response, now);
    if (!action && method === 'GET') return reply(response, 426, { error: 'update' });

    const bearer = request.headers.authorization;
    const owner = bearer === `Bearer ${room.owner.token}`;
    const member = owner ? room.owner : [...room.members.values()].find(entry => bearer === `Bearer ${entry.token}`);
    if (!member) return reply(response, 403, { error: 'removed' });
    if (action === 'annotations')
        return annotations(request, response, reply, room.annotations, member, owner,
            Number(url.searchParams.get('since') ?? 0), body, now, () => snapshot(room).peers, clock);
    if (action === 'session' && method === 'POST') {
        if (!validPeer(body.peer)) return reply(response, 400, { error: 'invalid_peer' });
        if ((member.peer && body.peer !== member.peer) ||
            [room.owner, ...room.members.values()].some(other => other !== member && other.peer === body.peer))
            return reply(response, 409, { error: 'peer_conflict' });
        member.peer = body.peer;
        delete member.joinAttempt;
        member.expiresAt = now + memberLeaseMs;
        return reply(response, 200, snapshot(room));
    }
    if (action === 'session' && method === 'DELETE' && !owner) {
        room.members.delete(member.key);
        room.annotations.waiters.get(member.key)?.(403);
        clearAnnotations(room.annotations, member.peer);
        return reply(response, 200, snapshot(room));
    }
    if (method === 'POST' && action?.endsWith('/nickname')) {
        const peer = action.split('/')[1];
        if (!owner && peer !== member.peer) return reply(response, 403, { error: 'owner_required' });
        const target = [room.owner, ...room.members.values()].find(entry => entry.peer === peer);
        if (!target) return reply(response, 404, { error: 'member_not_found' });
        // An older client can still clear its existing room alias.
        if (target !== member || body.name !== null) {
            const error = nicknameError(body.name);
            if (error) return reply(response, 400, { error });
        }
        if (target === member) delete target.nickname;
        else target.nickname = body.name.trim();
        return reply(response, 200, snapshot(room));
    }
    if (!owner) return reply(response, 403, { error: 'owner_required' });
    if (!action && method === 'POST') {
        if (!validLimit(body.limit)) return reply(response, 400, { error: 'invalid_limit' });
        room.limit = body.limit;
        return reply(response, 200, snapshot(room));
    }
    if (!action && method === 'DELETE') {
        rooms.delete(path[1]);
        closeAnnotations(room.annotations);
        return reply(response, 200, {});
    }
    if (action?.startsWith('members/') && method === 'DELETE') {
        const peer = action.slice('members/'.length);
        const removed = [...room.members.values()].find(entry => entry.peer === peer);
        if (!removed) return reply(response, 404, { error: 'member_not_found' });
        room.members.delete(removed.key);
        room.annotations.waiters.get(removed.key)?.(403);
        clearAnnotations(room.annotations, removed.peer);
        room.removed.add(removed.key);
        return reply(response, 200, snapshot(room));
    }
    return reply(response, 404, { error: 'not_found' });
}

export function createRoomServer({
    mediaEndpoint = process.env.SPECTATE_MEDIA_ENDPOINT ?? '127.0.0.1:7700',
    mediaIpv6Endpoint = process.env.SPECTATE_MEDIA_IPV6_ENDPOINT ?? '',
    clock = Date.now,
} = {}) {
    if (mediaIpv6Endpoint) {
        // Both literals address the same media process and peer identity.
        const v4 = /^([0-9.]+):([1-9][0-9]{0,4})$/.exec(mediaEndpoint);
        const v6 = /^\[([a-f0-9:]+)\]:([1-9][0-9]{0,4})$/i.exec(mediaIpv6Endpoint);
        if (!v4 || !v6 || !isIPv4(v4[1]) || !isIPv6(v6[1]) || Number(v4[2]) > 65535 || v4[2] !== v6[2])
            throw new Error('Expected two media addresses of the same server and port.');
    }
    const rooms = new Map();
    return createServer((request, response) => {
        handle(request, response, rooms, mediaEndpoint, mediaIpv6Endpoint, clock).catch(() => {
            if (!response.headersSent && !response.destroyed)
                reply(response, 400, { error: 'invalid_request' });
        });
    });
}

if (process.argv[1] && pathToFileURL(process.argv[1]).href === import.meta.url)
    createRoomServer().listen(Number(process.env.SPECTATE_ROOM_PORT ?? 8790), '127.0.0.1');
