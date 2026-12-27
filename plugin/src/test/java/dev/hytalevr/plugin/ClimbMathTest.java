package dev.hytalevr.plugin;

import static org.junit.jupiter.api.Assertions.assertArrayEquals;
import static org.junit.jupiter.api.Assertions.assertEquals;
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

    /** Hangs from a hold and pulls the hand down, with gravity and late, stepwise speeds. */
    private static double[] pull(double seconds, double handSpeed, int lateSteps) {
        final double dt = 1.0 / 90;
        double feet = 0, speed = 0, hand = 2.0, worst = 0;
        final double anchor = 2.0;
        final ArrayDeque<double[]> seen = new ArrayDeque<>();
        for (int i = 0; i * dt < seconds; i++) {
            hand -= handSpeed * dt;
            seen.add(new double[] {feet + hand});
            if (seen.size() > lateSteps) {
                final double old = seen.remove()[0];
                if (i % 3 == 0) {
                    speed = ClimbMath.hold(new double[] {0, anchor, 0}, new double[] {0, old, 0},
                            new double[] {0, -handSpeed, 0})[1];
                }
            }
            speed -= 32 * dt;
            feet += speed * dt;
            if (i * dt > 0.4) worst = Math.max(worst, Math.abs(feet + hand - anchor));
        }
        return new double[] {feet, worst};
    }

    @Test
    void pullingDownLiftsYouAsFar() {
        final double[] slow = pull(1.0, 0.6, 7);  // answers about 80 ms late
        assertEquals(0.6, slow[0], 0.2);
        assertTrue(slow[1] < 0.2, "the hand stays on its hold, off by " + slow[1]);
        final double[] still = pull(2.0, 0, 7);
        assertTrue(still[1] < 0.15, "hanging still sags " + still[1]);
    }

    @Test
    void speedsAreLimited() {
        final double[] none = {0, 0, 0};
        assertEquals(9, ClimbMath.hold(none, none, new double[] {0, -30, 0})[1], 1e-9);
        assertNull(ClimbMath.hold(none, new double[] {0, 1.5, 0}, none));
        assertArrayEquals(new double[] {0, 8, 0}, ClimbMath.fling(new double[] {0, -20, 0}), 1e-9);
    }

    @Test
    void goesOverALedge() {
        final List<double[]> wall = wall(3);
        final double[] feet = {0.5, 2.2, 0.31}, eye = {0.5, 3.8, 0.31}, hand = {0.5, 3.0, -0.1};
        final double[] spot = ClimbMath.over(feet, eye, hand, wall);
        assertNotNull(spot);
        assertEquals(3, spot[1], 1e-9);
        assertTrue(spot[2] < -0.3);
        // Not while the hand is still up, nor held on the wall's face.
        assertNull(ClimbMath.over(new double[] {0.5, 1.2, 0.31}, new double[] {0.5, 2.8, 0.31}, hand, wall));
        assertNull(ClimbMath.over(new double[] {0.5, 0.5, 0.31}, new double[] {0.5, 2.1, 0.31},
                new double[] {0.5, 1.5, 0}, wall));
        // Nor under a ceiling, or with a block on top.
        final List<double[]> low = new ArrayList<>(wall);
        low.add(block(0, 4, 0));
        assertNull(ClimbMath.over(feet, eye, hand, low));
        final List<double[]> full = new ArrayList<>(wall);
        full.add(block(0, 3, -2));
        full.add(block(0, 3, -1));
        assertNull(ClimbMath.over(feet, eye, hand, full));
    }

    @Test
    void theWayOverEndsOnTheLedge() {
        final double[] feet = {0.5, 2.2, 0.31}, spot = {0.5, 3, -0.45};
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
        assertArrayEquals(new double[] {0, 0, -1}, ClimbMath.stroke(new double[] {0, 0, -4}, new double[] {0, 0, -2}), 1e-9);
        assertNull(ClimbMath.stroke(new double[] {0, 0, -6}, new double[] {0, 0, -2}));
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
