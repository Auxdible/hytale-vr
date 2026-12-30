package dev.hytalevr.plugin;

/**
 * Lets go of the held item: where from (relative to the player's eye), which
 * way, and how hard (1 is as hard as Hytale throws it). {@code pointed} is a
 * tap of the trigger, which throws where the hand points as Hytale would,
 * rather than a throw by the arm. The look is Hytale's own, to match the axes.
 */
public record ThrowMessage(int id, double[] origin, double[] direction, double power, boolean pointed, double[] look) {
    /** The weakest throw, a toss. */
    static final double WEAKEST = 0.15;

    /** Parses "THROW id ox oy oz dx dy dz power arm|point lx ly lz"; returns null for anything else. */
    public static ThrowMessage parse(String line) {
        final String[] parts = line.trim().split("\\s+");
        if (parts.length != 13 || !parts[0].equals("THROW")) return null;
        final boolean pointed = parts[9].equals("point");
        if (!pointed && !parts[9].equals("arm")) return null;
        final double[] ray = Numbers.parse(parts, 2, 7);
        final double[] looking = Numbers.parse(parts, 10, 3);
        final double[] id = Numbers.parse(parts, 1, 1);
        if (ray == null || looking == null || id == null) return null;
        final double[] origin = {ray[0], ray[1], ray[2]};
        final double[] direction = RayMath.normalize(ray[3], ray[4], ray[5]);
        final double[] look = RayMath.normalize(looking[0], looking[1], looking[2]);
        if (direction == null || look == null || !Numbers.within(origin, 4)) return null;
        return new ThrowMessage((int) id[0], origin, direction, Math.clamp(ray[6], WEAKEST, 1.0), pointed, look);
    }
}
