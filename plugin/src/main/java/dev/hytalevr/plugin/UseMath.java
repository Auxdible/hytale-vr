package dev.hytalevr.plugin;

import java.util.List;

/** Engine-independent geometry: where to look so that Hytale uses the block a hand is at. */
public final class UseMath {
    /** How near a palm has to be to a block to grab it, in blocks. */
    static final double TOUCH = 0.18;

    private UseMath() {}

    /**
     * The way from the eye to a spot on the block, near the palm if it can be
     * seen there and else at its middle. Null when other blocks hide both:
     * Hytale would use those instead. Boxes are {minX, minY, minZ, maxX, maxY, maxZ}.
     */
    public static double[] look(double[] eye, double[] palm, List<double[]> block, List<double[]> others) {
        double[] nearest = null;
        for (double[] box : block) {
            if (nearest == null || HeadSpace.distance(palm, box) < HeadSpace.distance(palm, nearest)) nearest = box;
        }
        if (nearest == null) return null;
        // From the nearest point some way in, so a small error doesn't look past the edge.
        for (double in : new double[] {0.4, 1}) {
            final double[] way = new double[3];
            for (int axis = 0; axis < 3; axis++) {
                final double middle = (nearest[axis] + nearest[axis + 3]) * 0.5;
                final double at = Math.max(nearest[axis], Math.min(nearest[axis + 3], palm[axis]));
                way[axis] = at + (middle - at) * in - eye[axis];
            }
            final double[] look = RayMath.normalize(way[0], way[1], way[2]);
            if (look == null) continue;
            final double reached = first(eye, look, block);
            if (reached < first(eye, look, others)) return look;
        }
        return null;
    }

    /** How far along the ray the first of the boxes is, leaving out those the eye is in. */
    private static double first(double[] eye, double[] way, List<double[]> boxes) {
        double best = Double.POSITIVE_INFINITY;
        for (double[] box : boxes) {
            if (HeadSpace.distance(eye, box) <= 0) continue;
            final double t = RayMath.rayBoxEntry(eye[0], eye[1], eye[2], way[0], way[1], way[2],
                    box[0], box[1], box[2], box[3], box[4], box[5]);
            if (!Double.isNaN(t) && t < best) best = t;
        }
        return best;
    }
}
