package dev.hytalevr.plugin;

/**
 * A weapon or shield on the move: where the hand is (relative to the player's
 * eye), the way the blade points and how far it reaches, how wide it covers,
 * and how it's moving (blocks a second).
 */
public record GuardMessage(int hand, double[] origin, double[] direction, double reach, double width,
                           double[] motion, double[] look) {

    /** Parses "GUARD hand ox oy oz dx dy dz reach width mx my mz lx ly lz"; returns null for anything else. */
    public static GuardMessage parse(String line) {
        final String[] parts = line.trim().split("\\s+");
        if (parts.length != 16 || !parts[0].equals("GUARD")) return null;
        final double[] v = Numbers.parse(parts, 1, 15);
        if (v == null || v[0] != 0 && v[0] != 1) return null;
        final double[] origin = {v[1], v[2], v[3]};
        final double[] direction = RayMath.normalize(v[4], v[5], v[6]);
        final double[] look = RayMath.normalize(v[12], v[13], v[14]);
        if (direction == null || look == null || !Numbers.within(origin, 4)) return null;
        return new GuardMessage((int) v[0], origin, direction, Math.clamp(v[7], 0.1, 3.0),
                Math.clamp(v[8], 0.0, 0.8), new double[] {v[9], v[10], v[11]}, look);
    }
}
