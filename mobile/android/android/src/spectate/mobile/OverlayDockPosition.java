package spectate.mobile;

/** A dock remembers its nearest horizontal side and its relative vertical position. */
final class OverlayDockPosition {
    boolean right;
    float level;

    OverlayDockPosition(boolean right, float level) {
        this.right = right;
        this.level = clamp(level, 0f, 1f);
    }

    int x(int inset, int travel) {
        return inset + (right ? travel : 0);
    }

    int y(int inset, int buttonTravel, int windowTravel) {
        return inset + Math.min(Math.round(buttonTravel * level), windowTravel);
    }

    void snap(int x, int xTravel, int y, int yTravel) {
        if (xTravel > 0) right = x > xTravel / 2f;
        if (yTravel > 0) level = clamp((float) y / yTravel, 0f, 1f);
    }

    static float clamp(float value, float low, float high) {
        return Math.max(low, Math.min(value, high));
    }
}
