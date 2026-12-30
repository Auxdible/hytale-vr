package dev.hytalevr.plugin;

/**
 * Where a VR player's hands are, for the other players: "BODY hands lx ly lz
 * ax ay az tx ty tz" and nine numbers for the left and the right hand each.
 * hands says which ones are tracked (1 left + 2 right). Then Hytale's look
 * direction, the ways ahead and out of the top of your real head, and for each
 * hand where its palm is from the head (meters), which way its fingers point
 * and which way its thumb side faces, all in the client's axes.
 */
public record BodyMessage(int hands, double[] look, double[] ahead, double[] top, Hand left, Hand right) {
    /** One hand; the ways are unit directions. */
    public record Hand(double[] palm, double[] fingers, double[] thumb) {}

    /** Farther from the head than this, a hand isn't tracked right. */
    private static final double FARTHEST = 3;

    /** Returns null for anything else. */
    public static BodyMessage parse(String line) {
        final String[] parts = line.trim().split("\\s+");
        if (parts.length != 29 || !parts[0].equals("BODY")) return null;
        try {
            final int hands = Integer.parseInt(parts[1]);
            if (hands < 0 || hands > 3) return null;
            final double[] look = way(parts, 2), ahead = way(parts, 5), top = way(parts, 8);
            final Hand left = hand(parts, 11), right = hand(parts, 20);
            if (look == null || ahead == null || top == null) return null;
            if ((hands & 1) != 0 && left == null || (hands & 2) != 0 && right == null) return null;
            return new BodyMessage(hands, look, ahead, top, (hands & 1) != 0 ? left : null,
                    (hands & 2) != 0 ? right : null);
        } catch (NumberFormatException e) {
            return null;
        }
    }

    private static Hand hand(String[] parts, int at) {
        final double[] palm = new double[3];
        for (int i = 0; i < 3; i++) {
            palm[i] = Double.parseDouble(parts[at + i]);
            if (!(Math.abs(palm[i]) <= FARTHEST)) return null;
        }
        final double[] fingers = way(parts, at + 3), thumb = way(parts, at + 6);
        return fingers == null || thumb == null ? null : new Hand(palm, fingers, thumb);
    }

    private static double[] way(String[] parts, int at) {
        return RayMath.normalize(Double.parseDouble(parts[at]), Double.parseDouble(parts[at + 1]),
                Double.parseDouble(parts[at + 2]));
    }
}
