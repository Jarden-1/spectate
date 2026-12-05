const lifetimeMs = 2500;
const maxEvents = 96;

export function annotationState() {
    return { enabled: true, cursor: 0, events: [], cards: null, waiters: new Map() };
}

function unit(value) {
    return typeof value === 'number' && Number.isFinite(value) && value >= 0 && value <= 1;
}

function frame(value) {
    return Number.isSafeInteger(value) && value > 0;
}

function coordinate(point) {
    return Array.isArray(point) && point.length === 2 && point.every(unit);
}

function card(item) {
    return item && typeof item === 'object' &&
        typeof item.id === 'string' && /^[a-zA-Z0-9_-]{1,64}$/.test(item.id) &&
        typeof item.name === 'string' && item.name.length <= 100 &&
        Array.isArray(item.rect) && item.rect.length === 4 && item.rect.every(unit) &&
        item.rect[2] > 0 && item.rect[3] > 0 && item.rect[0] + item.rect[2] <= 1.001 &&
        item.rect[1] + item.rect[3] <= 1.001 &&
        Number.isInteger(item.tier) && item.tier >= 0 && item.tier <= 5 &&
        typeof item.details === 'string' && item.details.length <= 500;
}

function payload(state, member, since, now, peers) {
    return {
        cursor: state.cursor,
        enabled: state.enabled,
        selfColor: member.color,
        peers,
        events: state.events.filter(event => event.id > since && now - event.at < lifetimeMs)
            .map(({ at, ...event }) => ({ ...event, age: now - at })),
        cards: state.cards && state.cards.revision > since && now - state.cards.at < 5000
            ? { frame: state.cards.frame, items: state.cards.items } : null,
    };
}

function wake(state) {
    for (const send of state.waiters.values()) send();
}

export function clearAnnotations(state, peer = '') {
    if (peer) state.events = state.events.filter(event => event.peer !== peer);
    ++state.cursor;
    wake(state);
}

export function closeAnnotations(state) {
    for (const send of state.waiters.values()) send(404);
}

export function annotations(request, response, reply, state, member, owner, since, body, now, peers, clock) {
    if (!member.peer) return reply(response, 409, { error: 'no_peer' });

    if (request.method === 'GET') {
        if (!Number.isSafeInteger(since) || since < 0 || since > state.cursor)
            return reply(response, 400, { error: 'invalid_cursor' });
        if (since !== state.cursor || since === 0) {
            // A nonzero cursor lets a quiet, newly opened room use long polling too.
            if (state.cursor === 0) ++state.cursor;
            return reply(response, 200, payload(state, member, since, now, peers()));
        }
        state.waiters.get(member.key)?.(409);
        const send = (status = 200) => {
            cleanup();
            reply(response, status, status === 200 ? payload(state, member, since, clock(), peers()) : {});
        };
        const cleanup = () => {
            clearTimeout(timer);
            if (state.waiters.get(member.key) === send) state.waiters.delete(member.key);
            response.off('close', cleanup);
        };
        const timer = setTimeout(send, 16000);
        timer.unref();
        state.waiters.set(member.key, send);
        response.once('close', cleanup);
        return;
    }

    if (request.method !== 'POST') return reply(response, 405, { error: 'method' });
    if (body.kind === 'policy') {
        if (!owner) return reply(response, 403, { error: 'owner_required' });
        if (typeof body.enabled !== 'boolean') return reply(response, 400, { error: 'invalid_annotation' });
        state.enabled = body.enabled;
        if (!state.enabled) state.events = state.events.filter(event => event.peer === member.peer);
        clearAnnotations(state);
        return reply(response, 200, { enabled: state.enabled, cursor: state.cursor });
    }
    if (body.kind === 'cards') {
        if (!owner) return reply(response, 403, { error: 'owner_required' });
        if (!frame(body.frame) || !Array.isArray(body.cards) || body.cards.length > 32 || !body.cards.every(card))
            return reply(response, 400, { error: 'invalid_cards' });
        if ((member.cardsAt ?? 0) + 190 > now) return reply(response, 429, { error: 'rate_limit' });
        member.cardsAt = now;
        if (state.cards && body.frame <= state.cards.frame)
            return reply(response, 409, { error: 'stale_cards' });
        state.cards = { at: now, frame: body.frame, items: body.cards, revision: state.cursor + 1 };
        clearAnnotations(state);
        return reply(response, 200, { ok: true });
    }
    if (!owner && !state.enabled) return reply(response, 403, { error: 'annotations_disabled' });
    if (!['point', 'trail'].includes(body.kind) || !frame(body.frame) || !frame(body.stroke) ||
        !Array.isArray(body.points) || body.points.length === 0 || body.points.length > 12 ||
        !body.points.every(coordinate) || (body.kind === 'point' && body.points.length !== 1))
        return reply(response, 400, { error: 'invalid_annotation' });
    if ((member.annotationAt ?? 0) + 48 > now) return reply(response, 429, { error: 'rate_limit' });
    member.annotationAt = now;
    state.events = state.events.filter(event => now - event.at < lifetimeMs).slice(-(maxEvents - 1));
    state.events.push({ id: ++state.cursor, peer: member.peer, color: member.color, kind: body.kind,
        frame: body.frame, stroke: body.stroke, points: body.points, at: now });
    wake(state);
    return reply(response, 200, { ok: true });
}
