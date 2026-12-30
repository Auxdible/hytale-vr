package dev.hytalevr.plugin;

import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;

/** Which release this plugin is, so the mod can tell when it's from another one. */
final class Release {
    static final String VERSION = read();

    private Release() {}

    /** "HELLO", our name, the protocol and the release. */
    static String hello() {
        return "HELLO hytale-vr-plugin 1 " + VERSION;
    }

    private static String read() {
        try (InputStream in = Release.class.getResourceAsStream("/hytalevr-version.txt")) {
            return in == null ? "unknown" : new String(in.readAllBytes(), StandardCharsets.UTF_8).trim();
        } catch (IOException e) {
            return "unknown";
        }
    }
}
