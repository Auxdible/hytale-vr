package dev.hytalevr.plugin;

import static org.junit.jupiter.api.Assertions.assertEquals;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import org.junit.jupiter.api.Test;

class ReleaseTest {
    @Test
    void saysTheSameVersionAsTheMod() throws IOException {
        // Gradle runs tests from the plugin's folder.
        final String version = Files.readString(Path.of("../version.txt")).trim();
        assertEquals("HELLO hytale-vr-plugin 1 " + version, Release.hello());
    }
}
