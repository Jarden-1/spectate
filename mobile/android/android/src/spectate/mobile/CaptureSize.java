package spectate.mobile;

/** Long edge in pixels. The display density must survive rotation and resizing. */
public final class CaptureSize {
    public static final int HD = 1920;
    private static final int STANDARD = 1800;
    private static final int ULTRA = 2560;

    private CaptureSize() {}

    public static int limit(int requested) {
        return requested == STANDARD || requested == ULTRA ? requested : HD;
    }

    public static int[] fit(int width, int height, int dpi, int requested) {
        int source = Math.max(2, Math.max(width, height));
        int bound = Math.min(source, limit(requested));
        return new int[] { even(width, bound, source), even(height, bound, source), dpi };
    }

    private static int even(int side, int bound, int source) {
        return Math.max(2, (int) ((long) side * bound / source) & ~1);
    }
}
