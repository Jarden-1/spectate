package spectate.mobile;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InterruptedIOException;
import java.io.OutputStream;
import java.net.URI;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.function.IntConsumer;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

import javax.net.ssl.HttpsURLConnection;

/** The manifest contains data only. Neither the origin nor a path is supplied by the server. */
final class UpdateRelease {
    private static final String BASE = "https://bazaar.zhanghaoyang.cn/android-preview/";
    private static final Pattern LINE = Pattern.compile(
            "([1-9][0-9]{0,9}) ([0-9]{1,4}\\.[0-9]{1,4}\\.[0-9]{1,4}) ([1-9][0-9]{0,8}) ([0-9a-f]{64})\\n?");
    final long code;
    final String name;
    final long size;
    final String digest;

    UpdateRelease(String line) throws IOException {
        Matcher fields = LINE.matcher(line);
        if (!fields.matches()) throw new IOException("Invalid update metadata");
        code = Long.parseLong(fields.group(1));
        name = fields.group(2);
        size = Long.parseLong(fields.group(3));
        digest = fields.group(4);
        if (code > 2100000000L || size > 256L * 1024 * 1024)
            throw new IOException("Update exceeds limits");
    }

    boolean newerThan(long installed) {
        return code > installed;
    }

    private static HttpsURLConnection connect(String file) throws IOException {
        HttpsURLConnection connection = (HttpsURLConnection) URI.create(BASE + file).toURL().openConnection();
        connection.setConnectTimeout(10000);
        connection.setReadTimeout(15000);
        connection.setInstanceFollowRedirects(false);
        connection.setUseCaches(false);
        connection.setRequestProperty("Accept-Encoding", "identity");
        connection.setRequestProperty("X-Spectate-Preview", UpdateChannel.KEY);
        return connection;
    }

    static UpdateRelease latest() throws IOException {
        HttpsURLConnection request = connect("latest.txt");
        try {
            if (request.getResponseCode() != 200) throw new IOException("Manifest unavailable");
            try (InputStream in = request.getInputStream()) {
                ByteArrayOutputStream line = new ByteArrayOutputStream();
                for (int next; (next = in.read()) != -1;) {
                    if (line.size() >= 128) throw new IOException("Manifest too large");
                    line.write(next);
                }
                return new UpdateRelease(line.toString("US-ASCII"));
            }
        } finally {
            request.disconnect();
        }
    }

    void download(OutputStream file, IntConsumer progress) throws IOException {
        HttpsURLConnection request = connect(digest + ".apk");
        try {
            if (request.getResponseCode() != 200 || request.getContentLengthLong() != size)
                throw new IOException("Unexpected APK response");
            try (InputStream in = request.getInputStream()) {
                copyVerified(in, file, progress);
            }
        } finally {
            request.disconnect();
        }
    }

    void copyVerified(InputStream in, OutputStream out, IntConsumer progress) throws IOException {
        MessageDigest hash;
        try {
            hash = MessageDigest.getInstance("SHA-256");
        } catch (NoSuchAlgorithmException e) {
            throw new AssertionError(e);
        }
        byte[] buffer = new byte[65536];
        long total = 0;
        int last = -1;
        for (int count; (count = in.read(buffer)) != -1;) {
            if (Thread.currentThread().isInterrupted()) throw new InterruptedIOException();
            total += count;
            if (total > size) throw new IOException("APK too large");
            hash.update(buffer, 0, count);
            if (out != null) out.write(buffer, 0, count);
            int percent = (int) (total * 100 / size);
            if (percent != last) progress.accept(percent);
            last = percent;
        }
        StringBuilder actual = new StringBuilder(64);
        for (byte b : hash.digest()) {
            actual.append(Character.forDigit((b >> 4) & 15, 16));
            actual.append(Character.forDigit(b & 15, 16));
        }
        if (total != size || !digest.contentEquals(actual)) throw new IOException("Invalid APK");
    }
}
