package dev.hytalevr.plugin;

import java.util.List;

/** Engine-independent geometry: whether a leaning head is in, or through, a block. */
public final class HeadSpace {
    /** This close to a block counts as in it: half the distance between the eyes plus how near they draw. */
    static final double TOUCH = 0.12;
    /** Up to here is neither in nor clear, so a head held at the edge doesn't make the view blink. */
    static final double NEAR = 0.17;
    /**
     * How much of the way from the eye to the head must be solid to count as
     * leaning through a wall. Less is a straight line cutting a corner that the
     * head went around.
     */
    static final double THROUGH = 0.3;
    private static final double STEP = 0.02;

    public enum Place { CLEAR, NEAR, BLOCK }

    private HeadSpace() {}

    /**
     * Where a head at eye + offset is among solid boxes, each {minX, minY, minZ,
     * maxX, maxY, maxZ}. A box the eye itself is in doesn't count: that's a seat
     * or something else Hytale lets you be in.
     */
    public static Place check(double[] eye, double[] offset, List<double[]> boxes) {
        final double[] head = {eye[0] + offset[0], eye[1] + offset[1], eye[2] + offset[2]};
        final List<double[]> solid = new java.util.ArrayList<>();
        boolean near = false;
        for (double[] box : boxes) {
            final double fromEye = distance(eye, box);
            if (fromEye <= 0) continue;
            solid.add(box);
            // Standing right up against a block mustn't count until the head
            // goes nearer to it than the eye is.
            final double most = fromEye * 0.9;
            final double fromHead = distance(head, box);
            if (fromHead <= Math.min(TOUCH, most)) return Place.BLOCK;
            if (fromHead <= Math.min(NEAR, most)) near = true;
        }
        final double length = Math.sqrt(offset[0] * offset[0] + offset[1] * offset[1] + offset[2] * offset[2]);
        // Points along the way rather than a sum of lengths, since a block's boxes can overlap.
        final int steps = (int) Math.ceil(length / STEP);
        int inside = 0;
        for (int i = 0; i < steps; i++) {
            final double t = (i + 0.5) / steps;
            final double[] at = {eye[0] + offset[0] * t, eye[1] + offset[1] * t, eye[2] + offset[2] * t};
            for (double[] box : solid) {
                if (distance(at, box) <= 0) {
                    ++inside;
                    break;
                }
            }
        }
        if (inside > 0 && length * inside / steps >= THROUGH) return Place.BLOCK;
        return near ? Place.NEAR : Place.CLEAR;
    }

    /** How far a point is from a box, 0 inside it. */
    static double distance(double[] point, double[] box) {
        double sum = 0;
        for (int axis = 0; axis < 3; axis++) {
            final double d = Math.max(Math.max(box[axis] - point[axis], 0), point[axis] - box[axis + 3]);
            sum += d * d;
        }
        return Math.sqrt(sum);
    }
}
