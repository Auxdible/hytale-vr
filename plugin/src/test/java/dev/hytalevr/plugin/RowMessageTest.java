package dev.hytalevr.plugin;

import static org.junit.jupiter.api.Assertions.assertArrayEquals;
import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertNotNull;
import static org.junit.jupiter.api.Assertions.assertNull;
import static org.junit.jupiter.api.Assertions.assertTrue;

import org.junit.jupiter.api.Test;

class RowMessageTest {
    @Test
    void readsWhoDrawsTheOars() {
        assertEquals(RowMessage.Kind.OWN, RowMessage.parse("ROW own").kind());
        assertEquals(RowMessage.Kind.HYTALE, RowMessage.parse("ROW hytale").kind());
        assertNull(RowMessage.parse("ROW"));
        assertNull(RowMessage.parse("ROW own 1"));
        assertNull(RowMessage.parse("ROWS own"));
    }

    @Test
    void readsASplash() {
        final RowMessage splash = RowMessage.parse("ROW splash 1 -0.4000 0.75");
        assertNotNull(splash);
        assertEquals(1, splash.oar());
        assertEquals(-0.4, splash.sweep(), 1e-9);
        assertEquals(0.75, splash.strength(), 1e-9);
        assertNull(RowMessage.parse("ROW splash 2 0 1"));
        assertNull(RowMessage.parse("ROW splash 0 9 1"));
        assertNull(RowMessage.parse("ROW splash 0 0 2"));
        assertNull(RowMessage.parse("ROW splash 0 NaN 1"));
    }

    @Test
    void bladesAreOutOnTheirOwnSide() {
        // Facing -z, left is -x.
        final double[] ahead = {0, 0, -1};
        assertArrayEquals(new double[] {-2.52, 0.42, 0}, RowMessage.parse("ROW splash 0 0 1").blade(ahead), 1e-9);
        assertArrayEquals(new double[] {2.52, 0.42, 0}, RowMessage.parse("ROW splash 1 0 1").blade(ahead), 1e-9);
        // The handle pushed ahead, its blade is behind.
        assertTrue(RowMessage.parse("ROW splash 1 0.5 1").blade(ahead)[2] > 0.5);
        // Facing +x, left is -z.
        assertTrue(RowMessage.parse("ROW splash 0 0 1").blade(new double[] {1, 0, 0})[2] < -2);
    }
}
