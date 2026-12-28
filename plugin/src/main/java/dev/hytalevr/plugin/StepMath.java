package dev.hytalevr.plugin;

import java.util.List;

/** Which blocks Hytale would walk you up onto from where you stand. Kept free of Hytale's classes so it can be tested on its own. */
final class StepMath {
    /**
     * This near the middle of your body, sideways. The mod asks ten times a
     * second, in which a sprint covers 0.7 of a block, and your body takes 0.3.
     */
    static final double NEAR = 1.4;
    /** Lower than this is no step, like a carpet or what you stand on. */
    static final double LOWEST = 0.1;
    /** Hytale steps up one block; a bit more, for the moment you come down a slope to it. */
    static final double HIGHEST = 1.25;

    private StepMath() {}

    /** Whether one of the boxes is close by and low enough to be walked up onto. */
    static boolean inReach(double[] feet, List<double[]> boxes) {
        for (double[] box : boxes) {
            final double top = box[4] - feet[1];
            if (top < LOWEST || top > HIGHEST) continue;
            final double x = Math.max(0, Math.max(box[0] - feet[0], feet[0] - box[3]));
            final double z = Math.max(0, Math.max(box[2] - feet[2], feet[2] - box[5]));
            if (Math.hypot(x, z) <= NEAR) return true;
        }
        return false;
    }
}
