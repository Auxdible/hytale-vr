package dev.hytalevr.plugin;

/** Whether a moving blade or shield met a blow. Plain geometry, in blocks. */
final class ParryMath {
    /** How close to the blow's path a blade has to pass, on top of its own width. */
    static final double MARGIN = 0.45;
    /** The part of the way from you to who strikes that your weapon can meet the blow in. */
    static final double NEAREST = 0.1, FURTHEST = 2.5;

    private ParryMath() {}

    /**
     * Where a blade met a blow, or null when it didn't: it has to be between
     * the body and where the blow comes from, and not on its way out of there.
     *
     * @param chest  the body the blow is aimed at
     * @param source where the blow comes from
     */
    static double[] meets(double[] chest, double[] source, double[] hand, double[] way, double reach, double width,
                          double[] motion) {
        final double[] toSource = {source[0] - chest[0], source[1] - chest[1], source[2] - chest[2]};
        final double distance = Math.sqrt(dot(toSource, toSource));
        if (distance < 1e-3) return null;
        final double[] out = {toSource[0] / distance, toSource[1] / distance, toSource[2] / distance};
        // Pulling the weapon back out of the way isn't meeting the blow.
        final double speed = Math.sqrt(dot(motion, motion));
        if (speed < 1e-3 || dot(motion, out) < -0.6 * speed) return null;
        final double far = Math.min(distance, FURTHEST), near = Math.min(NEAREST, far * 0.5);
        final double[] from = {chest[0] + out[0] * near, chest[1] + out[1] * near, chest[2] + out[2] * near};
        final double[] along = {out[0] * (far - near), out[1] * (far - near), out[2] * (far - near)};
        final double[] blade = {way[0] * reach, way[1] * reach, way[2] * reach};
        final double[] at = nearest(hand, blade, from, along);
        final double[] onBlade = {hand[0] + blade[0] * at[0], hand[1] + blade[1] * at[0], hand[2] + blade[2] * at[0]};
        final double dx = onBlade[0] - from[0] - along[0] * at[1], dy = onBlade[1] - from[1] - along[1] * at[1],
                dz = onBlade[2] - from[2] - along[2] * at[1];
        // Blows come in at any height of the body, so up and down counts for less than to the side.
        return Math.sqrt(dx * dx + dy * dy * 0.45 + dz * dz) <= MARGIN + width ? onBlade : null;
    }

    /** How far along each of two segments (start and extent) they come closest, 0 to 1. */
    static double[] nearest(double[] p, double[] d, double[] q, double[] e) {
        final double[] r = {p[0] - q[0], p[1] - q[1], p[2] - q[2]};
        final double a = dot(d, d), b = dot(d, e), c = dot(e, e), dr = dot(d, r), er = dot(e, r);
        final double denominator = a * c - b * b;
        double s = denominator > 1e-9 ? clamp((b * er - c * dr) / denominator) : 0;
        double t = c > 1e-9 ? (b * s + er) / c : 0;
        if (t < 0 || t > 1) {
            t = clamp(t);
            s = a > 1e-9 ? clamp((b * t - dr) / a) : 0;
        }
        return new double[] {s, t};
    }

    private static double clamp(double value) {
        return Math.clamp(value, 0.0, 1.0);
    }

    private static double dot(double[] a, double[] b) {
        return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    }
}
