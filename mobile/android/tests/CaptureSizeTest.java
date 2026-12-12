package spectate.mobile;

import java.util.Arrays;

public final class CaptureSizeTest {
    private static void expect(int width, int height, int requested, int outputWidth, int outputHeight) {
        int[] actual = CaptureSize.fit(width, height, 440, requested);
        if (!Arrays.equals(actual, new int[] {outputWidth, outputHeight, 440}))
            throw new AssertionError(Arrays.toString(actual));
    }

    public static void main(String[] args) {
        expect(3200, 1440, 1800, 1800, 810);
        expect(3200, 1440, 1920, 1920, 864);
        expect(3200, 1440, 2560, 2560, 1152);
        expect(1440, 3200, 2560, 1152, 2560);
        expect(2400, 1080, 2560, 2400, 1080);
        expect(1920, 1080, 2560, 1920, 1080);
        expect(3840, 2160, 2560, 2560, 1440);
        expect(3840, 2160, -1, 1920, 1080);
        expect(3840, 2160, 4096, 1920, 1080);
        expect(1831, 969, 2560, 1830, 968);
        System.out.println("10 capture size cases passed");
    }
}
