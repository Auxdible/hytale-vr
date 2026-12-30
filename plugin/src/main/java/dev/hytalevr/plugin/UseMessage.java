package dev.hytalevr.plugin;

/**
 * Asks which blocks the player's hands could use: which hands are tracked (1
 * left + 2 right), Hytale's own look direction, and where the left and right
 * palms are from the player's eye, all in the client's axes.
 */
public record UseMessage(int id, int hands, double[] look, double[] left, double[] right) {

    /** Parses "USE id hands lx ly lz" and the two palms; returns null for anything else. */
    public static UseMessage parse(String line) {
        final String[] parts = line.trim().split("\\s+");
        if (parts.length != 12 || !parts[0].equals("USE")) return null;
        final double[] v = Numbers.parse(parts, 1, 11);
        if (v == null || v[0] != (int) v[0] || v[1] != (int) v[1] || v[1] < 0 || v[1] > 3) return null;
        final double[] look = RayMath.normalize(v[2], v[3], v[4]);
        final double[] left = {v[5], v[6], v[7]}, right = {v[8], v[9], v[10]};
        if (look == null || !Numbers.within(left, 4) || !Numbers.within(right, 4)) return null;
        return new UseMessage((int) v[0], (int) v[1], look, left, right);
    }
}
