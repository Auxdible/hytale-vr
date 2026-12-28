package dev.hytalevr.plugin;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertNotNull;
import static org.junit.jupiter.api.Assertions.assertNull;
import static org.junit.jupiter.api.Assertions.assertTrue;

import org.junit.jupiter.api.Test;

class RayMathTest {
    @Test
    void hitsBoxInFront() {
        final double t = RayMath.rayBoxEntry(0, 0.5, 0, 0, 0, -1, -0.5, 0, -3, 0.5, 1, -2);
        assertEquals(2.0, t, 1e-9);
    }

    @Test
    void missesBoxBehindOrBeside() {
        assertTrue(Double.isNaN(RayMath.rayBoxEntry(0, 0.5, 0, 0, 0, 1, -0.5, 0, -3, 0.5, 1, -2)));
        assertTrue(Double.isNaN(RayMath.rayBoxEntry(5, 0.5, 0, 0, 0, -1, -0.5, 0, -3, 0.5, 1, -2)));
    }

    @Test
    void leavesBoxOnFarSide() {
        assertEquals(3.0, RayMath.rayBoxExit(0, 0.5, 0, 0, 0, -1, -0.5, 0, -3, 0.5, 1, -2), 1e-6);
        assertTrue(Double.isNaN(RayMath.rayBoxExit(5, 0.5, 0, 0, 0, -1, -0.5, 0, -3, 0.5, 1, -2)));
    }

    @Test
    void insideBoxIsZero() {
        assertEquals(0.0, RayMath.rayBoxEntry(0, 0.5, -2.5, 1, 0, 0, -0.5, 0, -3, 0.5, 1, -2), 1e-9);
    }

    @Test
    void parsesDashboardSwing() {
        final SwingMessage swing = SwingMessage.parse(
                "SWING 1 0.2500 -0.3000 -0.1000 0.00000 -0.70711 -0.70711 3.500 0.00000 0.00000 -1.00000");
        assertNotNull(swing);
        assertEquals(1, swing.hand());
        assertEquals(-0.70711, swing.direction()[2], 1e-4);
        assertEquals(-1.0, swing.look()[2], 1e-9);
        assertNull(swing.fromOrigin());
    }

    @Test
    void parsesSwingWithItsPath() {
        final SwingMessage swing = SwingMessage.parse("SWING 0 0.25 -0.3 -0.1 1 0 0 3.5 0 0 -1"
                + " -0.25 -0.3 -0.1 -1 0 0 1.2");
        assertNotNull(swing);
        assertEquals(0, swing.hand());
        assertEquals(-0.25, swing.fromOrigin()[0], 1e-9);
        assertEquals(-1.0, swing.fromDirection()[0], 1e-9);
        assertEquals(1.2, swing.reach(), 1e-9);
    }

    @Test
    void parsesPunch() {
        final SwingMessage punch = SwingMessage.parse("SWING 0 0.25 -0.3 -0.1 0 0 -1 3.5 0 0 -1 fist");
        assertNotNull(punch);
        assertTrue(punch.fist());
        assertEquals(0, punch.hand());
        assertNull(punch.fromOrigin());
        assertFalse(SwingMessage.parse("SWING 0 0.25 -0.3 -0.1 0 0 -1 3.5 0 0 -1").fist());
        assertNull(SwingMessage.parse("SWING 0 0.25 -0.3 -0.1 0 0 -1 3.5 0 0 -1 foot"));
    }

    @Test
    void rejectsMalformedSwing() {
        assertNull(SwingMessage.parse("SWING 1 0 0 0 0 0 0 1 0 0 -1"));
        assertNull(SwingMessage.parse("SWING 1 99 0 0 0 0 -1 1 0 0 -1"));
        assertNull(SwingMessage.parse("SWING 1 0 0 0 0 0 -1 1"));
        assertNull(SwingMessage.parse("HELLO hytale-vr 1"));
        assertNull(SwingMessage.parse("SWING 1 a b c d e f g h i j"));
    }

    @Test
    void findsAxisFlipFromLooks() {
        assertEquals(AxisMapping.IDENTITY, AxisMapping.find(new double[] {0, 0, -1}, new double[] {0, 0, -1}));
        assertEquals(AxisMapping.FLIP_Z, AxisMapping.find(new double[] {0, 0, -1}, new double[] {0, 0, 1}));
        assertEquals(AxisMapping.FLIP_XZ, AxisMapping.find(new double[] {0.6, 0, -0.8}, new double[] {-0.6, 0, 0.8}));
        assertNull(AxisMapping.find(new double[] {0, 1, 0}, new double[] {0, 0, 1}));
    }
    @Test
    void sidewaysSlashSweepsThroughMobBesideThePointing() {
        // The hand points ahead (-z) the whole time but moves from the left to
        // the right; a mob one block ahead and a little right is never pointed
        // at from the start, but the blade passes through it.
        final double share = RayMath.sweepThroughBox(new double[] {-1, 0, 0}, new double[] {0, 0, -1},
                new double[] {1, 0, 0}, new double[] {0, 0, -1}, 1.5, 0.1,
                0.2, -0.5, -1.4, 0.8, 0.5, -0.6);
        assertTrue(share > 0);
    }

    @Test
    void wristFlickSweepsThroughMobBesideTheHand() {
        // The hand stays put and turns from pointing left to ahead and right.
        final double share = RayMath.sweepThroughBox(new double[] {0, 0, 0}, new double[] {-1, 0, 0},
                new double[] {0, 0, 0}, new double[] {0.7071, 0, -0.7071}, 1.2, 0.0,
                -0.3, -0.3, -1.2, 0.3, 0.3, -0.6);
        assertTrue(share > 0);
    }

    @Test
    void sweepMissesMobOutOfReach() {
        final double share = RayMath.sweepThroughBox(new double[] {-1, 0, 0}, new double[] {0, 0, -1},
                new double[] {1, 0, 0}, new double[] {0, 0, -1}, 1.0, 0.1,
                -0.5, -0.5, -4, 0.5, 0.5, -3);
        assertEquals(0.0, share, 1e-9);
    }

    @Test
    void shotsTurnToTheBarrelAndKeepTheirSpeedAndSpread() {
        final double[] look = {0, 0, -1}, way = RayMath.normalize(0.1, 0.05, -1);
        final double[] straight = RayMath.turnShot(new double[] {0, 0, -40}, look, way);
        for (int i = 0; i < 3; i++) assertEquals(way[i] * 40, straight[i], 1e-9);
        final double[] spread = RayMath.turnShot(new double[] {2, 0, -40}, look, way);
        assertEquals(Math.hypot(2, 40), Math.sqrt(spread[0] * spread[0] + spread[1] * spread[1] + spread[2] * spread[2]), 1e-9);
        assertEquals(2, spread[0] - straight[0], 0.1);
        assertEquals(null, RayMath.turnShot(new double[] {0, 0, 40}, look, way));
        assertEquals(null, RayMath.turnShot(new double[] {0, 0, 0}, look, way));
    }
}
