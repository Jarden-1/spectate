package spectate.mobile;

import java.io.ByteArrayInputStream;
import java.io.IOException;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.util.List;

public final class UpdateReleaseTest {
    private static final String HASH = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";

    private static void check(boolean ok) {
        if (!ok) throw new AssertionError();
    }

    public static void main(String[] args) throws IOException {
        UpdateRelease release = new UpdateRelease("17 0.1.16 3 " + HASH + "\n");
        check(release.newerThan(16) && !release.newerThan(17) && !release.newerThan(18));
        for (String line : List.of("", "0 1.2.3 1 " + HASH, "18 1.2.3 0 " + HASH,
                "18 0.0.0 268435457 " + HASH, "17 0.1.16 3 ../bad",
                "17 0.1.16 3 " + HASH + "\nmore", "17 0.1.16 3 " + HASH.toUpperCase())) {
            try {
                new UpdateRelease(line);
                throw new AssertionError("Accepted bad manifest");
            } catch (IOException expected) {}
        }
        for (String input : List.of("ab", "abc", "abcd", "abd")) {
            try {
                release.copyVerified(new ByteArrayInputStream(input.getBytes(StandardCharsets.US_ASCII)),
                        OutputStream.nullOutputStream(), percent -> check(percent <= 100));
                check(input.equals("abc"));
            } catch (IOException expected) {
                check(!input.equals("abc"));
            }
        }
        System.out.println("Version, manifest, length and hash checks passed");
        if (args.length == 2 && args[0].equals("--online")) {
            UpdateRelease online = UpdateRelease.latest();
            check(online.code == Long.parseLong(args[1]));
            check(!online.newerThan(online.code) && online.newerThan(online.code - 1));
            online.download(OutputStream.nullOutputStream(), percent -> {});
            System.out.println("Verified online " + online.name + " " + online.size + " " + online.digest);
        }
    }
}
