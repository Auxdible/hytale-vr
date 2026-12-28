package dev.hytalevr.plugin;

/**
 * A swing reported by the client: which hand, where it points (origin
 * relative to the player's eye), how fast it moved, and Hytale's own look
 * direction in the same axes so the axes can be checked against the server's.
 * Newer clients also send where the hand was and pointed a moment before the
 * swing and how far the held item reaches past the hand, so the blade's path
 * can be traced; older ones leave those null and 0. fist: that hand is empty,
 * whatever the other one holds.
 */
public record SwingMessage(int hand, double[] origin, double[] direction, double speed, double[] look,
                           double[] fromOrigin, double[] fromDirection, double reach, boolean fist) {

    /**
     * Parses "SWING hand ox oy oz dx dy dz speed lx ly lz [fx fy fz fdx fdy fdz reach]",
     * or "SWING hand ox oy oz dx dy dz speed lx ly lz fist" for an empty hand;
     * returns null for anything else.
     */
    public static SwingMessage parse(String line) {
        final String[] parts = line.trim().split("\\s+");
        final boolean fist = parts.length == 13 && parts[12].equals("fist");
        if ((parts.length != 12 && parts.length != 19 && !fist) || !parts[0].equals("SWING")) return null;
        try {
            final int hand = Integer.parseInt(parts[1]);
            final double[] values = new double[fist ? 10 : parts.length - 2];
            for (int i = 0; i < values.length; i++) {
                values[i] = Double.parseDouble(parts[2 + i]);
                if (!Double.isFinite(values[i])) return null;
            }
            // The origin is a hand offset from the eye: anything far away is bogus.
            for (int i = 0; i < 3; i++) {
                if (Math.abs(values[i]) > 4) return null;
            }
            final double[] direction = RayMath.normalize(values[3], values[4], values[5]);
            final double[] look = RayMath.normalize(values[7], values[8], values[9]);
            if (direction == null || look == null) return null;
            double[] fromOrigin = null;
            double[] fromDirection = null;
            double reach = 0;
            if (values.length == 17) {
                for (int i = 10; i < 13; i++) {
                    if (Math.abs(values[i]) > 4) return null;
                }
                fromOrigin = new double[] {values[10], values[11], values[12]};
                fromDirection = RayMath.normalize(values[13], values[14], values[15]);
                if (fromDirection == null) fromDirection = direction;
                reach = Math.max(0, Math.min(values[16], 4));
            }
            return new SwingMessage(hand == 0 ? 0 : 1,
                    new double[] {values[0], values[1], values[2]}, direction, values[6], look,
                    fromOrigin, fromDirection, reach, fist);
        } catch (NumberFormatException e) {
            return null;
        }
    }
}
