package dev.hytalevr.plugin;

import java.util.Arrays;

/**
 * How long one of Hytale's bows is drawn for each of its strengths, in
 * seconds, and the same steps made quick for a hand that pulls the string.
 */
record BowSteps(float[] at) {
    /** Seconds to a bow's full strength when it's quick. The VR mod counts on the same (kQuickDraw). */
    static final float QUICK = 0.18f;

    BowSteps {
        at = at.clone();
        Arrays.sort(at);
    }

    /** The quick time for one of the steps. */
    float quick(float step) {
        final float full = at.length > 0 ? at[at.length - 1] : 0;
        return full > QUICK ? step * QUICK / full : step;
    }

    /** The step a draw this long reaches with the quick times, as Hytale's client picks it: the last one passed. */
    float reached(float drawn) {
        float reached = drawn;
        for (float step : at) {
            if (quick(step) > drawn + 1e-4f) break;
            reached = step;
        }
        return reached;
    }
}
