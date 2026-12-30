package dev.hytalevr.plugin;

import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.util.List;
import org.junit.jupiter.api.Test;

class StepMathTest {
    private static final double[] FEET = {0.5, 64, 0.5};

    private static boolean reach(double x, double y, double z, double height) {
        return StepMath.inReach(FEET, List.of(new double[] {x, y, z, x + 1, y + height, z + 1}));
    }

    @Test
    void aBenchInFrontIsInReach() {
        assertTrue(reach(1, 64, 0, 1));    // right against it
        assertTrue(reach(1.8, 64, 0, 1));  // a step away
        assertTrue(reach(1, 64, 0, 0.5));  // a low chest
        assertTrue(reach(-1.8, 64, 0, 1));
        assertTrue(reach(0, 64, 1.8, 1));
    }

    @Test
    void oneFurtherOffIsNot() {
        assertFalse(reach(2.5, 64, 0, 1));
        assertFalse(reach(1.7, 64, 1.7, 1));  // off to the corner
        assertFalse(StepMath.inReach(FEET, List.of()));
    }

    @Test
    void neitherIsOneYouCouldNotStepUpOnto() {
        assertFalse(reach(1, 64, 0, 2));      // a door
        assertFalse(reach(1, 65, 0, 1));      // up on a wall
        assertFalse(reach(0, 63, 0, 1));      // you stand on it
        assertFalse(reach(1, 64, 0, 0.05));
    }
}
