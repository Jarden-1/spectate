package spectate.mobile;

import java.io.File;
import java.io.IOException;

public final class UpdateTransferTest {
    private static void check(boolean ok) {
        if (!ok) throw new AssertionError();
    }

    public static void main(String[] args) throws IOException {
        UpdateRelease release = new UpdateRelease("21 0.1.20 3 " + "a".repeat(64));
        UpdateTransfer state = new UpdateTransfer();
        int[] changes = {0};
        Runnable lobby = () -> changes[0]++;
        state.observe(lobby);
        int first = state.begin(release);
        state.progress(first, 20);
        check(changes[0] == 1 && state.status().contains("20%"));
        state.detach(lobby);
        state.progress(first, 65);
        check(changes[0] == 1 && state.running() && state.status().contains("65%"));
        File apk = new File("verified.apk");
        state.finish(first, apk);
        check(changes[0] == 1 && state.finished() && state.result() == apk && state.release() == release);
        state.clear();

        int cancelled = state.begin(release);
        state.clear();
        int retry = state.begin(release);
        state.observe(lobby);
        state.progress(cancelled, 90);
        state.finish(cancelled, apk);
        check(state.active(retry) && changes[0] == 1 && state.result() == null);
        try {
            state.begin(release);
            throw new AssertionError("Duplicate transfer");
        } catch (IllegalStateException expected) {}
        state.progress(retry, 100);
        check(state.status().contains("校验"));
        state.finish(retry, null);
        state.finish(retry, apk);
        check(state.finished() && !state.running() && state.result() == null && changes[0] == 3);
        System.out.println("Background, completion, cancellation, retry and stale callback checks passed");
    }
}
