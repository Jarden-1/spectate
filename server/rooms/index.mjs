import { randomBytes, randomInt } from 'node:crypto';
import { createServer } from 'node:http';

const alphabet = '23456789ABCDEFGHJKLMNPQRSTUVWXYZ';
const maxRooms = 256;
const roomLifetimeMs = 12 * 60 * 60 * 1000;
const mediaEndpoint = process.env.SPECTATE_MEDIA_ENDPOINT ?? '127.0.0.1:7700';
const rooms = new Map();

function reply(response, status, data) {
    response.writeHead(status, {
        'Content-Type': 'application/json; charset=utf-8',
        'Cache-Control': 'no-store',
    });
    response.end(JSON.stringify(data));
}

const server = createServer((request, response) => {
    const now = Date.now();
    for (const [code, room] of rooms) {
        if (room.expiresAt <= now) rooms.delete(code);
    }

    if (request.method === 'GET' && request.url === '/health') {
        return reply(response, 200, { status: 'ok' });
    }

    if (request.method === 'POST' && request.url === '/rooms') {
        if (rooms.size >= maxRooms) {
            return reply(response, 503, { error: 'Room capacity reached.' });
        }

        let code;
        do {
            code = Array.from({ length: 8 }, () => alphabet[randomInt(alphabet.length)]).join('');
        } while (rooms.has(code));

        const secret = randomBytes(16).toString('base64url');
        const link = `rats://r/${secret}?via=${mediaEndpoint}`;
        const ownerToken = randomBytes(32).toString('base64url');
        rooms.set(code, { link, ownerToken, expiresAt: now + roomLifetimeMs });
        return reply(response, 201, { code, link, ownerToken });
    }

    const match = /^\/rooms\/([23456789ABCDEFGHJKLMNPQRSTUVWXYZ]{8})$/.exec(request.url ?? '');
    const room = match && rooms.get(match[1]);
    if (room && request.method === 'GET') {
        return reply(response, 200, { link: room.link });
    }
    if (room && request.method === 'DELETE' &&
        request.headers.authorization === `Bearer ${room.ownerToken}`) {
        rooms.delete(match[1]);
        return reply(response, 200, {});
    }
    return reply(response, 404, { error: 'Room not found.' });
});

server.listen(Number(process.env.SPECTATE_ROOM_PORT ?? 8790), '127.0.0.1');

export { server };
