package dev.hytalevr.plugin;

/** Small, engine-independent geometry used to aim swings. */
public final class RayMath {
    private RayMath() {}

    /**
     * A shot's velocity turned from the way the player looks to the way the
     * barrel points, as fast as before. What it was off the look, as a gun's
     * spread is, it's off the barrel too. Null when the shot doesn't go the way
     * the player looks, or stands still.
     */
    public static double[] turnShot(double[] velocity, double[] look, double[] way) {
        final double speed = Math.sqrt(velocity[0] * velocity[0] + velocity[1] * velocity[1] + velocity[2] * velocity[2]);
        final double[] shot = normalize(velocity[0], velocity[1], velocity[2]);
        if (shot == null || shot[0] * look[0] + shot[1] * look[1] + shot[2] * look[2] < 0.7) return null;
        final double[] turned = normalize(shot[0] + way[0] - look[0], shot[1] + way[1] - look[1], shot[2] + way[2] - look[2]);
        if (turned == null) return null;
        return new double[] {turned[0] * speed, turned[1] * speed, turned[2] * speed};
    }

    /**
     * Distance along a ray to where it enters an axis-aligned box, or NaN when it
     * misses or the box lies entirely behind the origin. A ray starting inside
     * the box reports 0.
     */
    public static double rayBoxEntry(double ox, double oy, double oz,
                                     double dx, double dy, double dz,
                                     double minX, double minY, double minZ,
                                     double maxX, double maxY, double maxZ) {
        double near = Double.NEGATIVE_INFINITY;
        double far = Double.POSITIVE_INFINITY;
        final double[] origin = {ox, oy, oz};
        final double[] direction = {dx, dy, dz};
        final double[] min = {minX, minY, minZ};
        final double[] max = {maxX, maxY, maxZ};
        for (int axis = 0; axis < 3; axis++) {
            if (Math.abs(direction[axis]) < 1e-9) {
                if (origin[axis] < min[axis] || origin[axis] > max[axis]) return Double.NaN;
                continue;
            }
            double t1 = (min[axis] - origin[axis]) / direction[axis];
            double t2 = (max[axis] - origin[axis]) / direction[axis];
            if (t1 > t2) {
                final double swap = t1;
                t1 = t2;
                t2 = swap;
            }
            near = Math.max(near, t1);
            far = Math.min(far, t2);
            if (near > far) return Double.NaN;
        }
        if (far < 0) return Double.NaN;
        return Math.max(near, 0);
    }

    /**
     * Distance along a ray to where it leaves an axis-aligned box, or NaN when
     * it misses the box.
     */
    public static double rayBoxExit(double ox, double oy, double oz,
                                    double dx, double dy, double dz,
                                    double minX, double minY, double minZ,
                                    double maxX, double maxY, double maxZ) {
        // Leaving the box forward is entering it backward from far along the ray.
        final double reach = 1e4;
        final double back = rayBoxEntry(ox + dx * reach, oy + dy * reach, oz + dz * reach, -dx, -dy, -dz,
                minX, minY, minZ, maxX, maxY, maxZ);
        return Double.isNaN(back) ? Double.NaN : reach - back;
    }

    /** Points along the blade, from the hand to the tip, each sweep sample checks. */
    static final int BLADE_SAMPLES = 8;
    /** Moments between the swing's start and end each sweep checks. */
    static final int SWEEP_SAMPLES = 6;

    /**
     * How much of a blade's swing passes through an axis-aligned box: the blade
     * runs from the hand along its direction for reach, and moves from where
     * it was (from) to where it is (to). Returns the share of sampled blade
     * points, 0 to 1, that fall inside the box grown by margin on every side.
     */
    public static double sweepThroughBox(double[] fromOrigin, double[] fromDirection,
                                         double[] toOrigin, double[] toDirection, double reach, double margin,
                                         double minX, double minY, double minZ,
                                         double maxX, double maxY, double maxZ) {
        int inside = 0;
        int total = 0;
        for (int i = 0; i < SWEEP_SAMPLES; i++) {
            final double t = SWEEP_SAMPLES == 1 ? 1 : (double) i / (SWEEP_SAMPLES - 1);
            final double ox = fromOrigin[0] + (toOrigin[0] - fromOrigin[0]) * t;
            final double oy = fromOrigin[1] + (toOrigin[1] - fromOrigin[1]) * t;
            final double oz = fromOrigin[2] + (toOrigin[2] - fromOrigin[2]) * t;
            double[] d = normalize(fromDirection[0] + (toDirection[0] - fromDirection[0]) * t,
                    fromDirection[1] + (toDirection[1] - fromDirection[1]) * t,
                    fromDirection[2] + (toDirection[2] - fromDirection[2]) * t);
            if (d == null) d = toDirection;  // turned right around: take where it ended
            for (int j = 1; j <= BLADE_SAMPLES; j++) {
                final double along = reach * j / BLADE_SAMPLES;
                final double x = ox + d[0] * along, y = oy + d[1] * along, z = oz + d[2] * along;
                ++total;
                if (x >= minX - margin && x <= maxX + margin && y >= minY - margin && y <= maxY + margin
                        && z >= minZ - margin && z <= maxZ + margin) {
                    ++inside;
                }
            }
        }
        return total == 0 ? 0 : (double) inside / total;
    }

    /** Returns the vector scaled to unit length, or null when it has no direction. */
    public static double[] normalize(double x, double y, double z) {
        final double length = Math.sqrt(x * x + y * y + z * z);
        if (!(length > 1e-6) || !Double.isFinite(length)) return null;
        return new double[] {x / length, y / length, z / length};
    }

    /** How close something flying passes to a point, from this long ago until this far ahead (seconds). */
    public static double passes(double[] at, double[] velocity, double[] point, double behind, double ahead) {
        final double speed2 = velocity[0] * velocity[0] + velocity[1] * velocity[1] + velocity[2] * velocity[2];
        double t = 0;
        if (speed2 > 1e-9)
            t = ((point[0] - at[0]) * velocity[0] + (point[1] - at[1]) * velocity[1]
                    + (point[2] - at[2]) * velocity[2]) / speed2;
        t = Math.clamp(t, -behind, ahead);
        final double dx = at[0] + velocity[0] * t - point[0], dy = at[1] + velocity[1] * t - point[1],
                dz = at[2] + velocity[2] * t - point[2];
        return Math.sqrt(dx * dx + dy * dy + dz * dz);
    }
}
