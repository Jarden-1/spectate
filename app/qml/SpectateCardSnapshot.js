.pragma library

function fromCommand(request) {
    if (request?.action !== "visibleCards" || typeof request.value !== "string") return null
    try {
        const snapshot = JSON.parse(request.value)
        return Number.isSafeInteger(snapshot?.frame) && snapshot.frame > 0 && Array.isArray(snapshot.cards)
            && snapshot.cards.every(card => Array.isArray(card?.rect) && card.rect.length === 4 && card.rect.every(Number.isFinite))
            ? snapshot : null
    } catch (error) {
        return null
    }
}
