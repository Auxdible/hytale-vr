package dev.hytalevr.plugin;

import static org.junit.jupiter.api.Assertions.assertArrayEquals;
import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertTrue;

import org.junit.jupiter.api.Test;

class ChestWatchTest {
    private static final long MS = 1_000_000L;

    @Test
    void keepsAChestFromOpeningToClosing() {
        final ChestWatch chest = new ChestWatch();
        chest.want(0);
        chest.used(500 * MS);
        assertTrue(chest.keepsPage(510 * MS));
        assertTrue(chest.keepsOpened(7, 520 * MS));
        assertEquals(7, chest.open());
        assertTrue(chest.keepsChange(7));
        assertFalse(chest.keepsChange(8));
        assertArrayEquals(new int[] {7}, chest.all());
        assertTrue(chest.keepsClosed(7));
        assertEquals(ChestWatch.NONE, chest.open());
        assertFalse(chest.keepsClosed(7));
    }

    @Test
    void leavesOtherWindowsAlone() {
        final ChestWatch chest = new ChestWatch();
        assertFalse(chest.keepsOpened(1, 0), "nothing was used");
        chest.used(0);
        assertFalse(chest.keepsPage(1), "the mod never asked");
        chest.want(0);
        chest.used(MS);
        assertTrue(chest.keepsOpened(1, 2 * MS));
        assertFalse(chest.keepsOpened(2, 3 * MS), "one window for each use");
        chest.used(4 * MS);
        assertFalse(chest.keepsOpened(3, 5 * MS + ChestWatch.COMES), "long after it");
        chest.used(2 * MS + ChestWatch.WANTED);
        assertFalse(chest.keepsPage(3 * MS + ChestWatch.WANTED), "the mod stopped asking");
    }

    @Test
    void theNewestChestIsTheOpenOne() {
        final ChestWatch chest = new ChestWatch();
        chest.want(0);
        chest.used(0);
        chest.keepsOpened(1, 0);
        chest.used(0);
        chest.keepsOpened(2, 0);
        assertTrue(chest.keepsClosed(1));
        assertEquals(2, chest.open());
    }
}
