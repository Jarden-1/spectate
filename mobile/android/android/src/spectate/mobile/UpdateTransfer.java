package spectate.mobile;

import java.io.File;

/** Main-thread handoff between the service and the currently visible lobby. */
final class UpdateTransfer {
    private Runnable observer;
    private int generation;
    private UpdateRelease release;
    private int percent;
    private boolean running;
    private boolean finished;
    private File result;

    int begin(UpdateRelease next) {
        if (running || finished) throw new IllegalStateException("Transfer already pending");
        release = next;
        percent = 0;
        running = true;
        return ++generation;
    }

    boolean active(int ticket) {
        return running && ticket == generation;
    }

    boolean running() { return running; }
    boolean finished() { return finished; }
    UpdateRelease release() { return release; }
    File result() { return result; }

    String status() {
        return percent == 100 ? "正在校验安装包…" : "正在下载 " + percent + "%";
    }

    void observe(Runnable listener) {
        observer = listener;
    }

    void detach(Runnable listener) {
        if (observer == listener) observer = null;
    }

    void progress(int ticket, int value) {
        if (!active(ticket)) return;
        percent = value;
        if (observer != null) observer.run();
    }

    void finish(int ticket, File apk) {
        if (!active(ticket)) return;
        running = false;
        finished = true;
        result = apk;
        if (observer != null) observer.run();
    }

    void clear() {
        running = false;
        finished = false;
        result = null;
        release = null;
    }
}
