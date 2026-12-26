package dev.hytalevr.plugin;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertNotNull;
import static org.junit.jupiter.api.Assertions.assertNull;
import static org.junit.jupiter.api.Assertions.assertTrue;

import dev.hytalevr.plugin.ArcMath.Cell;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import org.junit.jupiter.api.Test;

/** You stand at (0.5, 0, 0.5) on a flat floor, whose blocks are at y = -1, and throw toward +X. */
class ArcMathTest {
    private static final double[] AHEAD = {1, 0, 0};
    private final Map<List<Integer>, Cell> placed = new HashMap<>();
    private int floor = -1;

    private void put(int x, int y, int z, Cell cell) {
        placed.put(List.of(x, y, z), cell);
    }

    private void wall(int x, int fromY, int toY) {
        for (int y = fromY; y <= toY; y++) for (int z = -3; z <= 3; z++) put(x, y, z, Cell.SOLID);
    }

    private ArcMath.Result aim(double... direction) {
        return ArcMath.trace(new double[] {0.5, 0, 0.5}, new double[] {0.5, 1.6, 0.5}, new double[] {0.7, 1.25, 0.5},
                RayMath.normalize(direction[0], direction[1], direction[2]),
                (x, y, z) -> placed.getOrDefault(List.of(x, y, z), y <= floor ? Cell.SOLID : Cell.OPEN));
    }

    @Test
    void landsOnTheFloor() {
        final ArcMath.Result r = aim(AHEAD);
        assertTrue(r.ok());
        assertEquals(0.5, r.time(), 1e-6);  // 1.25 blocks down at 10 per second squared
        assertEquals(0, r.y(), 1e-9);
        assertEquals(4.65, r.x(), 1e-6);    // 4.7, kept off the block's edge
        assertEquals(0.5, r.z(), 1e-9);
    }

    @Test
    void neverGoesFurtherThanItsReach() {
        for (int degrees = -80; degrees <= 80; degrees += 2) {
            for (floor = -7; floor <= -1; floor++) {
                final double a = Math.toRadians(degrees);
                final ArcMath.Result r = aim(Math.cos(a), Math.sin(a), 0);
                if (!r.ok()) continue;
                assertTrue(r.x() - 0.5 <= ArcMath.REACH);
                assertTrue(r.y() >= -4);
            }
        }
    }

    @Test
    void dropsFourBlocksAndNoMore() {
        floor = -5;
        assertTrue(aim(1, -1, 0).ok());
        assertEquals(-4, aim(1, -1, 0).y(), 1e-9);
        floor = -6;
        assertFalse(aim(1, -1, 0).ok());
    }

    @Test
    void climbsOneBlockButNotTwo() {
        wall(3, 0, 0);
        final ArcMath.Result side = aim(1, -0.2, 0);
        assertTrue(side.ok());
        assertEquals(1, side.y(), 1e-9);
        assertEquals(3.35, side.x(), 1e-6);
        wall(3, 0, 1);
        assertFalse(aim(1, -0.2, 0).ok());
        assertFalse(aim(0.24, 0.97, 0).ok());  // lobbed up onto its top
    }

    @Test
    void stopsAtAWall() {
        wall(3, 0, 6);
        final ArcMath.Result r = aim(AHEAD);
        assertFalse(r.ok());
        assertEquals((3 - 0.7) / 8, r.time(), 1e-6);
    }

    @Test
    void needsRoomToStand() {
        put(4, 1, 0, Cell.SOLID);  // a ceiling one block over the landing
        wall(4, 1, 1);
        assertFalse(aim(1, -0.3, 0).ok() && aim(1, -0.3, 0).x() > 4);
        placed.clear();
        wall(3, 0, 0);
        wall(3, 2, 2);  // a one-block gap over a step
        assertFalse(aim(1, -0.2, 0).ok());
        placed.clear();
        wall(3, 0, 0);
        wall(2, 1, 1);  // the step is free, but something hangs over the way up
        assertFalse(aim(1, -1.2, 0).ok() && aim(1, -1.2, 0).x() > 3);
    }

    @Test
    void ceilingStopsIt() {
        floor = -1;
        for (int x = 0; x < 9; x++) wall(x, 3, 3);
        assertFalse(aim(1, 2, 0).ok());
    }

    @Test
    void notIntoWaterOrUnloadedBlocks() {
        put(4, 0, 0, Cell.FLUID);
        final ArcMath.Result wet = aim(AHEAD);
        assertFalse(wet.ok());
        assertEquals(0.5, wet.time(), 1e-6);
        put(4, 0, 0, Cell.OPEN);
        assertTrue(aim(AHEAD).ok());
        put(4, -1, 0, Cell.UNKNOWN);
        assertFalse(aim(AHEAD).ok());
    }

    @Test
    void handThroughAWallGetsNowhere() {
        final ArcMath.Result r = ArcMath.trace(new double[] {0.5, 0, 0.5}, new double[] {0.5, 1.6, 0.5},
                new double[] {2.5, 1.3, 0.5}, AHEAD, (x, y, z) -> x == 1 || y < 0 ? Cell.SOLID : Cell.OPEN);
        assertFalse(r.ok());
        assertEquals(0, r.time());
    }

    @Test
    void worksBelowZeroAndBackward() {
        final ArcMath.Result r = ArcMath.trace(new double[] {-10.5, -20, -7.5}, new double[] {-10.5, -18.4, -7.5},
                new double[] {-10.5, -18.75, -7.5}, new double[] {0, 0, -1},
                (x, y, z) -> y < -20 ? Cell.SOLID : Cell.OPEN);
        assertTrue(r.ok());
        assertEquals(-20, r.y(), 1e-9);
        assertEquals(-11.5, r.z(), 1e-6);
    }

    @Test
    void parsesRequests() {
        final TeleportMessage arc = TeleportMessage.parse("ARC 12 0.2 -0.3 0.1 0 0 -2 1 0 0");
        assertNotNull(arc);
        assertEquals(12, arc.id());
        assertFalse(arc.jump());
        assertEquals(-1, arc.ray().direction()[2], 1e-9);
        assertEquals("ARC 12 walk", arc.reply("walk"));
        final TeleportMessage jump = TeleportMessage.parse("JUMP 0 0.2 -0.3 0.1 0 0 -1 1 0 0");
        assertNotNull(jump);
        assertTrue(jump.jump());
        assertEquals("JUMP 0 ok", jump.reply("ok"));
        assertNull(TeleportMessage.parse("ARC x 0.2 -0.3 0.1 0 0 -1 1 0 0"));
        assertNull(TeleportMessage.parse("ARC 1 9 0 0 0 0 -1 1 0 0"));  // a hand 9 blocks away
        assertNull(TeleportMessage.parse("ARC 1"));
        assertNull(TeleportMessage.parse("AIM 1 0.2 -0.3 0.1 0 0 -1 1 0 0"));
    }

    @Test
    void axesOnlyFromATellingLook() {
        final double[] client = RayMath.normalize(1, -0.3, 1);
        final double[] server = RayMath.normalize(1, -0.3, -1);
        assertEquals(AxisMapping.FLIP_Z, AxisMapping.findClear(client, server));
        assertNull(AxisMapping.findClear(new double[] {0.05, -0.998, 0.05}, new double[] {0.05, -0.998, -0.05}));
        assertNull(AxisMapping.findClear(new double[] {1, 0, 0.01}, new double[] {1, 0, -0.01}));
    }
}
