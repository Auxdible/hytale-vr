package dev.hytalevr.plugin;

import static org.junit.jupiter.api.Assertions.assertEquals;

import org.junit.jupiter.api.Test;

class BowStepsTest {
    /** Hytale's shortbow, in no order. */
    private static final float[] SHORTBOW = {1.2f, 0.1f, 0.0f, 0.3f, 0.9f, 0.6f};

    @Test
    void fullStrengthComesQuickly() {
        final BowSteps bow = new BowSteps(SHORTBOW);
        assertEquals(BowSteps.QUICK, bow.quick(1.2f), 1e-6f);
        assertEquals(1.2f, bow.reached(BowSteps.QUICK));
        assertEquals(1.2f, bow.reached(3f));
    }

    @Test
    void bothSidesPickTheSameShot() {
        final BowSteps bow = new BowSteps(SHORTBOW);
        for (float step : SHORTBOW) {
            assertEquals(step, bow.reached(bow.quick(step)));
            assertEquals(step, bow.reached(bow.quick(step) + 0.005f));
        }
        assertEquals(0.9f, bow.reached(bow.quick(1.2f) - 0.005f));
    }

    @Test
    void aBowThatsQuickAlreadyStaysAsItIs() {
        final BowSteps bow = new BowSteps(new float[] {0.05f, 0.1f});
        assertEquals(0.05f, bow.quick(0.05f));
        assertEquals(0.1f, bow.reached(0.12f));
    }
}
