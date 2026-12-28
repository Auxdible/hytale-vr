package dev.hytalevr.plugin;

import static org.junit.jupiter.api.Assertions.assertArrayEquals;
import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertNotNull;
import static org.junit.jupiter.api.Assertions.assertNull;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.List;
import org.junit.jupiter.api.Test;

class ClimbMathTest {
    private static double[] block(int x, int y, int z) {
        return new double[] {x, y, z, x + 1, y + 1, z + 1};
    }

    /** A wall of the given height at z = -1..0, and one block deep ground behind its top. */
    private static List<double[]> wall(int height) {
        final List<double[]> boxes = new ArrayList<>();
        for (int x = -2; x <= 2; x++) {
            for (int y = 0; y < height; y++) boxes.add(block(x, y, -1));
            boxes.add(block(x, height - 1, -2));
        }
        return boxes;
    }

    /**
     * Holds on and moves the hand, as Hytale's client and the mod do it: 60 steps
     * a second, a new speed every other one that arrives late, gravity on the
     * player's own speed until the next, and the wall stopping what goes into it.
     * Returns where the feet end, and how far they were from where the hand wants
     * them at most in the second half.
     */
    private static double[] pull(double[] feet, double[] handSpeed, double seconds, int late, List<double[]> solid) {
        final double dt = 1.0 / 60;
        final double[] start = feet.clone(), wanted = feet.clone();
        double[] speed = new double[3];
        double fall = 0, worst = 0;
        final ArrayDeque<double[]> sent = new ArrayDeque<>();
        for (int step = 0; step * dt < seconds; step++) {
            final double[] ask = new double[3];
            for (int i = 0; i < 3; i++) {
                wanted[i] -= handSpeed[i] * dt;
                ask[i] = 5 * (wanted[i] - feet[i]) - handSpeed[i];  // climb_speed in hand_moves.h
            }
            ask[1] += ClimbMath.LIFT;
            sent.add(ask);
            if (sent.size() > late) {
                final double[] arrived = sent.remove();
                if (step % 2 == 0) {
                    speed = ClimbMath.along(feet, ClimbMath.limit(arrived, ClimbMath.MAX_SPEED), solid);
                    fall = 0;
                }
            }
            fall -= 32 * dt;
            for (int i = 0; i < 3; i++) {
                final double from = feet[i];
                feet[i] += (speed[i] + (i == 1 ? fall : 0)) * dt;
                if (inside(feet, solid)) feet[i] = from;
                speed[i] *= 0.97;
            }
            if (step * dt > seconds / 2) worst = Math.max(worst, Math.hypot(feet[0] - wanted[0], feet[1] - wanted[1]));
        }
        return new double[] {feet[0] - start[0], feet[1] - start[1], feet[2] - start[2], worst};
    }

    private static boolean inside(double[] feet, List<double[]> solid) {
        for (double[] b : solid) {
            if (feet[0] + 0.3 > b[0] && feet[0] - 0.3 < b[3] && feet[1] + 1.8 > b[1] && feet[1] < b[4]
                    && feet[2] + 0.3 > b[2] && feet[2] - 0.3 < b[5]) return true;
        }
        return false;
    }

    @Test
    void youGoWithYourHand() {
        final int late = 6;  // a tenth of a second
        final double[] up = pull(new double[] {0.5, 0, 0.31}, new double[] {0, -0.8, 0}, 1, late, List.of());
        assertEquals(0.8, up[1], 0.15);
        assertTrue(up[3] < 0.2, "off by " + up[3]);
        final double[] still = pull(new double[] {0.5, 0, 0.31}, new double[3], 2, late, List.of());
        assertTrue(still[3] < 0.15, "hanging still sags " + still[3]);
    }

    @Test
    void goesSidewaysAlongAWall() {
        // Pulling yourself at the wall a bit at the same time, as you would.
        final double[] side = pull(new double[] {0, 1, 0.31}, new double[] {-0.8, 0, 0.4}, 1, 6, wall(4));
        assertEquals(0.8, side[0], 0.15);
        assertEquals(0, side[2], 0.02);
    }

    @Test
    void goesAroundACorner() {
        // Along the wall past its end, then in around it.
        final List<double[]> corner = List.of(block(0, 0, -1), block(0, 1, -1), block(0, 2, -1));
        final double[] feet = {0.8, 0.5, 0.31};
        pull(feet, new double[] {-0.8, 0, 0.2}, 1, 6, corner);
        assertTrue(feet[0] > 1.3, "past the corner, at " + feet[0]);
        pull(feet, new double[] {0.2, 0, 0.8}, 1, 6, corner);
        assertTrue(feet[2] < -0.2 && feet[0] >= 1.3, "around it, at " + feet[0] + " " + feet[2]);
    }

    @Test
    void onlyTheWallsWayStops() {
        final double[] feet = {0.5, 1, 0.3};
        assertArrayEquals(new double[] {2, 3, 0}, ClimbMath.along(feet, new double[] {2, 3, -4}, wall(4)), 1e-9);
        assertArrayEquals(new double[] {2, 3, 4}, ClimbMath.along(feet, new double[] {2, 3, 4}, wall(4)), 1e-9);
        assertArrayEquals(new double[] {0, 0, -4}, ClimbMath.along(new double[] {0.5, 1, 1.5}, new double[] {0, 0, -4},
                wall(4)), 1e-9, "far enough off it's still free");
    }

    @Test
    void speedsAreLimited() {
        final double[] none = {0, 0, 0};
        assertEquals(10, ClimbMath.hold(none, none, new double[] {0, 30, 0})[1], 1e-9);
        assertNull(ClimbMath.hold(none, new double[] {0, 1.5, 0}, none));
        assertArrayEquals(new double[] {0, 8, 0}, ClimbMath.fling(new double[] {0, 20, 0}), 1e-9);
    }

    @Test
    void aStrokeTakesYouABitAndEnds() {
        double[] speed = {0, 0, -5};
        double went = 0;
        for (int step = 0; step < 120; step++) {
            went -= speed[2] / 60;
            speed = ClimbMath.glide(speed, 1.0 / 60);
        }
        assertTrue(went > 2 && went < 2.7, "went " + went);
        assertTrue(-speed[2] < 0.2);
    }

    @Test
    void swimmingKeepsYouUp() {
        assertEquals(1.2, ClimbMath.afloat(0, 0.5, 0), 1e-9);
        assertEquals(0, ClimbMath.afloat(1.2, 0.5, 0), 1e-9);
        assertEquals(0, ClimbMath.afloat(0, 2, 0), 1e-9, "you sink again once you stop");
        assertEquals(0, ClimbMath.afloat(0, 0.5, -1), 1e-9, "diving goes down");
    }

    private static final double[] AHEAD = {0, 0, -1};

    private static double[] over(double[] feet, double level, double[] hand, List<double[]> solid) {
        return ClimbMath.over(feet, level, ClimbMath.OVER, AHEAD, hand, solid);
    }

    @Test
    void goesOverALedge() {
        final List<double[]> wall = wall(3);
        // Your eyes are just over the edge: high enough.
        final double[] feet = {0.5, 1.6, 0.31}, hand = {0.5, 3.0, -0.1};
        final double[] spot = over(feet, 3.2, hand, wall);
        assertNotNull(spot);
        assertEquals(3, spot[1], 1e-9);
        assertTrue(spot[2] < -0.3);
        // Not while they're still below it, unless you let go about there.
        assertNull(over(feet, 3.0, hand, wall));
        assertNotNull(ClimbMath.over(feet, 3.0, ClimbMath.OVER_LET_GO, AHEAD, hand, wall));
        assertNull(ClimbMath.over(feet, 2.7, ClimbMath.OVER_LET_GO, AHEAD, hand, wall));
        // Held on the wall's side near its top it works too, but not further down.
        assertNotNull(over(feet, 3.2, new double[] {0.5, 2.5, 0}, wall));
        assertNull(over(new double[] {0.5, 0.5, 0.31}, 2.1, new double[] {0.5, 1.5, 0}, wall));
        // Nor under a ceiling, or with a block on top.
        final List<double[]> low = new ArrayList<>(wall);
        low.add(block(0, 4, 0));
        assertNull(over(feet, 3.4, hand, low));
        final List<double[]> full = new ArrayList<>(wall);
        for (int x = -1; x <= 1; x++) {
            full.add(block(x, 3, -2));
            full.add(block(x, 3, -1));
        }
        assertNull(over(feet, 3.4, hand, full));
    }

    @Test
    void theHandMayHoldOnBesideYou() {
        // Past the hand there's no wall any more; ahead of you there is.
        final List<double[]> narrow = List.of(block(0, 0, -1), block(0, 1, -1), block(0, 2, -1));
        final double[] feet = {0.2, 1.6, 0.31}, hand = {0.9, 3.0, -0.02};
        final double[] spot = over(feet, 3.3, hand, narrow);
        assertNotNull(spot);
        assertTrue(spot[0] < 1 && spot[2] < 0);
    }

    @Test
    void yourViewIsAheadWhileYouPull() {
        assertEquals(2.4, ClimbMath.eyeLevel(2, 2), 1e-9);
        assertEquals(2.6, ClimbMath.eyeLevel(2, 9), 1e-9);
        assertEquals(2, ClimbMath.eyeLevel(2, -3), 1e-9);
    }

    @Test
    void pushingOffStillDropsYou() {
        final double[] feet = {0.5, 1.6, 0.31}, hand = {0.5, 3.0, -0.1};
        assertTrue(ClimbMath.pushesOff(feet, hand, new double[] {0, 0, 2}));
        assertTrue(ClimbMath.pushesOff(feet, hand, new double[] {0, -1, 0}));
        assertFalse(ClimbMath.pushesOff(feet, hand, new double[] {0, 0.2, 0.2}));
        assertTrue(ClimbMath.pulls(feet, hand, new double[] {0, 0, -1}), "pulling yourself in over it");
        assertFalse(ClimbMath.pulls(feet, hand, new double[] {1, 0, 0}), "along it");
    }

    @Test
    void theWayOverEndsOnTheLedge() {
        final double[] feet = {0.5, 1.4, 0.31}, spot = {0.5, 3, -0.45};
        double[] speed = null;
        int steps = 0;
        for (; steps < 40; steps++) {
            speed = ClimbMath.overSpeed(feet, spot);
            if (speed == null) break;
            // Hytale's wall keeps you out until you're above it.
            for (int i = 0; i < 3; i++) feet[i] += speed[i] / 30;
            if (feet[1] < 3) feet[2] = Math.max(feet[2], 0.3);
        }
        assertNull(speed);
        assertTrue(steps < 30, "took " + steps + " ticks");
        assertTrue(feet[1] >= 3 && feet[2] < -0.2);
    }

    @Test
    void strokesAddUpToAMost() {
        final double[] still = {0, 0, 0};
        assertArrayEquals(new double[] {0, 0, -2}, ClimbMath.stroke(still, new double[] {0, 0, -2}), 1e-9);
        assertArrayEquals(new double[] {0, 0, -1}, ClimbMath.stroke(new double[] {0, 0, -6}, new double[] {0, 0, -2}), 1e-9);
        assertNull(ClimbMath.stroke(new double[] {0, 0, -8}, new double[] {0, 0, -2}));
        // One the other way always stops you.
        assertArrayEquals(new double[] {0, 0, 2}, ClimbMath.stroke(new double[] {0, 0, -6}, new double[] {0, 0, 2}), 1e-9);
        assertNull(ClimbMath.stroke(still, still));
    }

    @Test
    void reach() {
        assertEquals(0.1, ClimbMath.nearest(new double[] {0.5, 0.5, 0.1}, wall(3)), 1e-9);
        assertEquals(Double.POSITIVE_INFINITY, ClimbMath.nearest(new double[] {0, 0, 0}, List.of()));
    }

    @Test
    void aDriftedHandGoesBackToTheWall() {
        assertArrayEquals(new double[] {0.5, 0.5, 0}, ClimbMath.grasp(new double[] {0.5, 0.5, 0.4}, wall(3), 0.6), 1e-9);
        assertArrayEquals(new double[] {0.5, 0.5, -0.2}, ClimbMath.grasp(new double[] {0.5, 0.5, -0.2}, wall(3), 0.6), 1e-9);
        assertNull(ClimbMath.grasp(new double[] {0.5, 0.5, 0.7}, wall(3), 0.6));
    }

    @Test
    void parsesMoves() {
        final String numbers = " 0 0 -1 -0.2 -0.3 -0.4 0.2 -0.3 -0.4 0 -1 0 0 0 -0.5";
        final MoveMessage move = MoveMessage.parse("MOVE 7 2 1 3" + numbers);
        assertNotNull(move);
        assertEquals(7, move.id());
        assertEquals(1, move.hold());
        assertArrayEquals(new double[] {0.2, -0.3, -0.4}, move.right(), 1e-9);
        assertArrayEquals(new double[] {0, 0, -0.5}, move.push(), 1e-9);
        assertEquals(0, MoveMessage.parse("MOVE 7 2 1 2" + numbers).hold(), "an untracked hand can't hold");
        assertNull(MoveMessage.parse("MOVE 7 3 1 3" + numbers));
        assertNull(MoveMessage.parse("MOVE 7 2 1 3 0 0 -1"));
        assertNull(MoveMessage.parse("MOVE 7 2 1 3" + numbers.replace("-0.2", "NaN")));
        assertNull(MoveMessage.parse("MOVE 7 2 1 3" + numbers.replace("-0.2", "9")));
    }
}
