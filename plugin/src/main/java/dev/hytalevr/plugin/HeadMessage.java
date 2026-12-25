package dev.hytalevr.plugin;

/**
 * Asks whether the player's head is in a block: where it is relative to the
 * player's eye, plus Hytale's own look direction in the same axes so the axes
 * can be checked against the server's.
 */
public record HeadMessage(double[] offset, double[] look) {

    /** Parses "HEAD ox oy oz lx ly lz"; returns null for anything else. */
    public static HeadMessage parse(String line) {
        final String[] parts = line.trim().split("\\s+");
        if (parts.length != 7 || !parts[0].equals("HEAD")) return null;
        try {
            final double[] values = new double[6];
            for (int i = 0; i < values.length; i++) {
                values[i] = Double.parseDouble(parts[1 + i]);
                if (!Double.isFinite(values[i])) return null;
            }
            for (int i = 0; i < 3; i++) {
                if (Math.abs(values[i]) > 4) return null;
            }
            final double[] look = RayMath.normalize(values[3], values[4], values[5]);
            if (look == null) return null;
            return new HeadMessage(new double[] {values[0], values[1], values[2]}, look);
        } catch (NumberFormatException e) {
            return null;
        }
    }
}
