package dev.hytalevr.plugin;

/**
 * Moving with your hands: "MOVE id climb hold hands lx ly lz" and four times
 * three numbers. climb is what may be climbed (0 nothing, 1 ladders and vines,
 * 2 any block), hold the hand holding on (0 none, 1 left, 2 right) and hands
 * which ones are tracked (1 left + 2 right). Then Hytale's look direction, where
 * the left and right palms are from the player's eye, how fast the player
 * should go for the hand to stay on its hold (or, just let go, how it throws
 * them), and what swim strokes push since the last message (blocks a second),
 * all in the client's axes.
 */
public record MoveMessage(int id, int climb, int hold, int hands, double[] look, double[] left, double[] right,
                          double[] speed, double[] push) {

    /** Returns null for anything else. */
    public static MoveMessage parse(String line) {
        final String[] parts = line.trim().split("\\s+");
        if (parts.length != 20 || !parts[0].equals("MOVE")) return null;
        try {
            final int id = Integer.parseInt(parts[1]), climb = Integer.parseInt(parts[2]);
            final int hold = Integer.parseInt(parts[3]), hands = Integer.parseInt(parts[4]);
            if (climb < 0 || climb > 2 || hold < 0 || hold > 2 || hands < 0 || hands > 3) return null;
            final double[] look = vector(parts, 5, 2);
            final double[] left = vector(parts, 8, 4), right = vector(parts, 11, 4);
            final double[] speed = vector(parts, 14, 40), push = vector(parts, 17, 40);
            if (look == null || left == null || right == null || speed == null || push == null) return null;
            final double[] way = RayMath.normalize(look[0], look[1], look[2]);
            if (way == null) return null;
            // A hand that isn't tracked can't hold on.
            return new MoveMessage(id, climb, (hands & hold) != 0 ? hold : 0, hands, way, left, right, speed, push);
        } catch (NumberFormatException e) {
            return null;
        }
    }

    private static double[] vector(String[] parts, int at, double most) {
        final double[] v = new double[3];
        for (int i = 0; i < 3; i++) {
            v[i] = Double.parseDouble(parts[at + i]);
            if (!(Math.abs(v[i]) <= most)) return null;
        }
        return v;
    }
}
