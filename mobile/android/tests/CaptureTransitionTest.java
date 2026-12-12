package spectate.mobile;

public final class CaptureTransitionTest {
    private static void check(boolean ok) {
        if (!ok) throw new AssertionError();
    }

    public static void main(String[] args) {
        CaptureTransition state = new CaptureTransition();
        check(state.sample(1178, 2560, 480, 2560, false, 0)[0] == 1178);
        state.resize(2560, 1178);
        check(state.sample(2560, 1178, 480, 2560, false, 1) == null);
        check(state.sample(2560, 1178, 480, 2560, false, 1)[0] == 2560);
        state.resize(2560, 1178);
        check(state.sample(2560, 1178, 480, 2560, false, 1)[1] == 1178);
        state.resize(1178, 2560);
        for (int i = 0; i < 20; ++i)
            check(state.sample(1178, 2560, 480, 2560, false, 2) == null);
        state.resize(2560, 1178);
        check(state.sample(2560, 1178, 480, 2560, false, 3) == null);
        check(state.sample(2560, 1178, 480, 2560, false, 3)[0] == 2560);
        state.visibility(false);
        state.visibility(true);
        check(state.sample(2560, 1178, 480, 2560, false, 3) == null);
        check(state.sample(2560, 1178, 480, 2560, false, 3)[0] == 2560);
        state.visibility(false);
        check(state.sample(2560, 1178, 480, 2560, false, 3) == null);
        state.visibility(true);
        check(state.sample(2560, 1178, 480, 2560, true, 4) == null);
        check(state.sample(2560, 1178, 480, 2560, false, 4) == null);
        check(state.sample(2560, 1178, 480, 2560, false, 4)[0] == 2560);
        CaptureTransition legacy = new CaptureTransition();
        check(legacy.sample(2560, 1178, 480, 1920, false, 0)[0] == 1920);
        check(legacy.sample(1178, 2560, 480, 1920, false, 0) == null);
        check(legacy.sample(2560, 1178, 480, 1920, false, 0)[1] == 882);
        for (int[] size : new int[][] {{800, 360}, {600, 280}, {320, 720}, {280, 260}}) {
            OverlayMenuLayout layout = new OverlayMenuLayout(size[0], size[1], 1.35f);
            check(layout.bodyHeight + 56 <= size[1] && layout.width <= size[0]);
        }
        System.out.println("PASS rotation, relaunch, visibility, wake, landscape menu bounds");
    }
}
