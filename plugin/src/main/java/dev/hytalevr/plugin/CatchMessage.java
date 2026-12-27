package dev.hytalevr.plugin;

/** A hand closing on the air, relative to the player's eye, to grab something flying past it. */
public record CatchMessage(int hand, double[] palm, double[] look) {

    /** Parses "CATCH hand px py pz lx ly lz"; returns null for anything else. */
    public static CatchMessage parse(String line) {
        final String[] parts = line.trim().split("\\s+");
        if (parts.length != 8 || !parts[0].equals("CATCH")) return null;
        final double[] values = Numbers.parse(parts, 1, 7);
        if (values == null || values[0] != 0 && values[0] != 1) return null;
        final double[] palm = {values[1], values[2], values[3]};
        final double[] look = RayMath.normalize(values[4], values[5], values[6]);
        if (look == null || !Numbers.within(palm, 4)) return null;
        return new CatchMessage((int) values[0], palm, look);
    }
}
