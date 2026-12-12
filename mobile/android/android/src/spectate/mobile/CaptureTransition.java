package spectate.mobile;

/** Projection callbacks and the watcher share only these values, never a binder call. */
public final class CaptureTransition {
    private int width, height, epoch;
    private boolean visible = true;
    private boolean started, landscape, pending;

    public synchronized void resize(int w, int h) {
        if (w <= 0 || h <= 0 || (w == width && h == height)) return;
        width = w;
        height = h;
        pending = true;
    }

    public synchronized void visibility(boolean shown) {
        if (visible != shown) pending = true;
        visible = shown;
    }

    // A null result after start pauses the reader. A fresh one must be attached
    // even if the game ends up at exactly the old size after a quick task switch.
    public synchronized int[] sample(int physicalWidth, int physicalHeight, int dpi,
                                     int limit, boolean asleep, int displayEpoch) {
        int w = width > 0 ? width : physicalWidth;
        int h = height > 0 ? height : physicalHeight;
        if (epoch != displayEpoch) pending = true;
        epoch = displayEpoch;
        if (started && (asleep || !visible || (landscape && w < h))) return null;
        if (started && pending) {
            pending = false;
            return null;
        }
        started = true;
        pending = false;
        // The Bazaar runs in landscape. Do not switch the encoder to a portrait
        // launcher/lock screen or publish a portrait frame under landscape metadata.
        landscape |= w > h;
        return CaptureSize.fit(w, h, dpi, limit);
    }
}
