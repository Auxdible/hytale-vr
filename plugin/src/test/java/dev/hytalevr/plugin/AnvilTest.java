package dev.hytalevr.plugin;

import static org.junit.jupiter.api.Assertions.assertArrayEquals;
import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertNotNull;
import static org.junit.jupiter.api.Assertions.assertNull;

import org.junit.jupiter.api.Test;

class AnvilTest {
    @Test
    void readsEachStep() {
        final CraftMessage pick = CraftMessage.parse("CRAFT 7 pick 3 0 0 -2");
        assertNotNull(pick);
        assertEquals(7, pick.id());
        assertEquals(CraftMessage.Step.PICK, pick.step());
        assertEquals(3, pick.choice());
        assertArrayEquals(new double[] {0, 0, -1}, pick.look(), 1e-9);
        assertEquals(-1, CraftMessage.parse("CRAFT 7 pick -1 0 0 -2").choice());
        assertEquals(CraftMessage.Step.BLOW, CraftMessage.parse("CRAFT 8 blow 0 1 0 0").step());
        assertEquals(CraftMessage.Step.OPEN, CraftMessage.parse("CRAFT 9 open 0 1 0 0").step());
        assertEquals(CraftMessage.Step.BACK, CraftMessage.parse("CRAFT 9 back 0 1 0 0").step());
        assertEquals(CraftMessage.Step.UPGRADE, CraftMessage.parse("CRAFT 9 upgrade 0 1 0 0").step());
    }

    @Test
    void refusesBrokenLines() {
        assertNull(CraftMessage.parse("CRAFT 7 melt 0 0 0 -1"));
        assertNull(CraftMessage.parse("CRAFT 7 look 0 0 0 0"));
        assertNull(CraftMessage.parse("CRAFT 7 look 0 0 0"));
        assertNull(CraftMessage.parse("CRAFT x look 0 0 0 -1"));
        assertNull(CraftMessage.parse("CRAFT 7 pick 0.5 0 0 -1"));
    }

    @Test
    void theBarIsOnTheAnvilWhicheverWayItFaces() {
        // The anvil's own box, x -1 to 0.3 and z 0 to 1 from its first cell, as Hytale turns it.
        final double[][] boxes = {{-1, 0, 0.3, 1}, {0, 0.7, 1, 2}, {0.7, 0, 2, 1}, {0, -1, 1, 0.3}};
        for (int quarters = 0; quarters < 4; quarters++) {
            final double[] bar = AnvilMath.bar(10, 64, -20, quarters);
            final double x = bar[0] - 10, z = bar[2] + 20;
            final double[] box = boxes[quarters];
            assertEquals(65, bar[1], 1e-9);
            assertEquals(true, x > box[0] && x < box[2] && z > box[1] && z < box[3], "turned " + quarters);
        }
    }

    @Test
    void aBlowForEverySecond() {
        assertEquals(3, AnvilMath.blows(3, 0));
        assertEquals(4, AnvilMath.blows(3.5, 0));
        assertEquals(5, AnvilMath.blows(5, 0));
        assertEquals(4, AnvilMath.blows(5, 0.3));
        assertEquals(1, AnvilMath.blows(0, 0));
        assertEquals(10, AnvilMath.blows(500, 0));
        assertEquals(1, AnvilMath.blows(Double.NaN, 0));
    }
}
