package dev.hytalevr.plugin;

import static org.junit.jupiter.api.Assertions.assertArrayEquals;
import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertNotNull;
import static org.junit.jupiter.api.Assertions.assertNull;

import java.util.List;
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

    @Test
    void readsTheStepsOfEveryBench() {
        for (CraftMessage.Step step : CraftMessage.Step.values())
            assertEquals(step, CraftMessage.parse("CRAFT 1 " + step.name().toLowerCase(java.util.Locale.ROOT) + " 2003 1 0 0").step());
    }

    @Test
    void workIsDoneOnTopOfATable() {
        final AnvilMath.Spot table = AnvilMath.spot(List.of(new double[] {10, 64, 5, 12, 65, 6}), 64, 0);
        assertArrayEquals(new double[] {11, 65, 5.7}, table.at(), 1e-9);
        assertArrayEquals(new double[] {-1, 1, -0.7, 0.3, 1},
                new double[] {table.x0(), table.x1(), table.z0(), table.z1(), table.tall()}, 1e-9);
        // Turned a quarter, its length lies the other way.
        final AnvilMath.Spot turned = AnvilMath.spot(List.of(new double[] {10, 64, 5, 11, 65, 7}), 64, 1);
        assertEquals(1, turned.x1(), 1e-9);
        assertEquals(6, turned.at()[2], 1e-9);
    }

    @Test
    void aBackWallIsNotTheTableAndAFurnaceIsWorkedInFront() {
        final AnvilMath.Spot walled = AnvilMath.spot(
                List.of(new double[] {0, 0, 0, 1, 1, 1}, new double[] {0, 0, 0, 1, 2, 0.3}), 0, 0);
        assertEquals(1, walled.at()[1], 1e-9);
        final AnvilMath.Spot furnace = AnvilMath.spot(List.of(new double[] {0, 0, 0, 1, 2, 1}), 0, 0);
        assertArrayEquals(new double[] {0.5, 1, 1.05}, furnace.at(), 1e-9);
        assertEquals(-0.05, furnace.z1(), 1e-9);
        // Over a campfire, not down in it.
        assertEquals(0.7, AnvilMath.spot(List.of(new double[] {0, 0, 0, 1, 0.4, 1}), 0, 0).at()[1], 1e-9);
        assertNull(AnvilMath.spot(List.of(), 0, 0));
    }

    @Test
    void saysWhatAnItemLooksLikeOnce() {
        assertEquals("WORK look 0 {ore}\nWORK part 0 1 2 Ore\t@0\nWORK part 1 1 2 Ore\t@0\nWORK lay 3 {}",
                AnvilCraft.joined(List.of("WORK part 0 1 2 Ore\t{ore}", "WORK part 1 1 2 Ore\t{ore}", "WORK lay 3 {}")));
    }

    @Test
    void oneFiveTenThenAll() {
        assertEquals(5, AnvilMath.amount(1, 37));
        assertEquals(10, AnvilMath.amount(5, 37));
        assertEquals(37, AnvilMath.amount(10, 37));
        assertEquals(1, AnvilMath.amount(37, 37));
        assertEquals(3, AnvilMath.amount(1, 3));
        assertEquals(1, AnvilMath.amount(1, 1));
        assertEquals(10, AnvilMath.amount(5, 10));
    }

    @Test
    void theBenchYouLookAt() {
        final double[] eye = {0, 1.6, 0};
        assertEquals(0, AnvilMath.aside(eye, new double[] {0, 0, 1}, new double[] {0, 1.6, 3}), 1e-9);
        assertEquals(1, AnvilMath.aside(eye, new double[] {0, 0, 1}, new double[] {1, 1.6, 3}), 1e-9);
        assertEquals(3, AnvilMath.aside(eye, new double[] {0, 0, 1}, new double[] {0, 1.6, -3}), 1e-9);
    }
}
