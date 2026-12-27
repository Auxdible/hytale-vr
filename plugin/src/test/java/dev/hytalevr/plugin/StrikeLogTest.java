package dev.hytalevr.plugin;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertNull;

import org.junit.jupiter.api.Test;

class StrikeLogTest {
    private final StrikeLog log = new StrikeLog();

    @Test
    void saysEachStrikeOnceAndItsHitOnce() {
        assertEquals("STRIKE cut", log.see(5, 2, false, false));
        assertNull(log.see(5, 2, false, false));
        assertEquals("STRIKE cut hit", log.see(5, 2, false, true));
        assertNull(log.see(5, 2, false, true));
        assertEquals("STRIKE stab hit", log.see(5, 7, true, true));
        assertNull(log.see(5, 7, true, false));
    }

    @Test
    void neverRunsOut() {
        for (int chain = 0; chain < 1000; ++chain) {
            assertEquals("STRIKE cut", log.see(chain, 0, false, false));
            assertNull(log.see(chain, 0, false, false));
            if (chain > 0) assertNull(log.see(chain - 1, 0, false, false));
        }
    }
}
