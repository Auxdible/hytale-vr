package dev.hytalevr.plugin;

/**
 * What the mod says about the oars of the boat its player rows: who draws
 * them, or that a blade (0 the left oar's, 1 the right one's) went into the
 * water, how far its handle was swung ahead (radians) and how hard.
 */
public record RowMessage(Kind kind, int oar, double sweep, double strength) {
    public enum Kind {
        /** The mod draws the oars in its player's hands: Hytale's own are in the way. */
        OWN,
        /** Hytale draws them. */
        HYTALE,
        SPLASH
    }

    /** Parses "ROW own", "ROW hytale" or "ROW splash oar sweep strength"; returns null for anything else. */
    public static RowMessage parse(String line) {
        final String[] parts = line.trim().split("\\s+");
        if (parts.length < 2 || !parts[0].equals("ROW")) return null;
        if (parts.length == 2 && parts[1].equals("own")) return new RowMessage(Kind.OWN, 0, 0, 0);
        if (parts.length == 2 && parts[1].equals("hytale")) return new RowMessage(Kind.HYTALE, 0, 0, 0);
        if (parts.length != 5 || !parts[1].equals("splash")) return null;
        final double[] v = Numbers.parse(parts, 2, 3);
        if (v == null || (v[0] != 0 && v[0] != 1) || Math.abs(v[1]) > Math.PI / 2 || v[2] < 0 || v[2] > 1) return null;
        return new RowMessage(Kind.SPLASH, (int) v[0], v[1], v[2]);
    }

    /** Where that blade is from the boat, in blocks: ahead is the way the boat faces, level and one long. */
    public double[] blade(double[] ahead) {
        // As the mod draws them: the lock, the reach of an oar and the water's height.
        final double side = (oar == 0 ? 1 : -1) * (0.82 + 1.7 * Math.cos(sweep)), along = -1.7 * Math.sin(sweep);
        // Left of ahead, with y up.
        final double leftX = ahead[2], leftZ = -ahead[0];
        return new double[] {leftX * side + ahead[0] * along, 0.42, leftZ * side + ahead[2] * along};
    }
}
