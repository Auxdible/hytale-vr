package dev.hytalevr.plugin;

/** Engine-independent sums for the Blacksmith's Anvil: where its parts are, and how many blows a weapon takes. */
public final class AnvilMath {
    /**
     * Where a bar lies on the anvil, in blocks from the middle of the bottom of
     * the block's first cell: on the end away from the forge, clear of the
     * hammer the model has lying in the middle. From Weapon.blockymodel, 32
     * units a block.
     */
    static final double[] BAR = {-1.236, 1.0, 0.176};
    /** The side you stand on, away from the weapon rack, and the way toward the forge. */
    static final double[] FRONT = {0, 0, 1}, ALONG = {1, 0, 0};

    private AnvilMath() {}

    /** Turns a way by quarter turns about the vertical, as Hytale turns a block's boxes. */
    public static double[] turn(double[] way, int quarters) {
        final int c = new int[] {1, 0, -1, 0}[quarters & 3], s = new int[] {0, 1, 0, -1}[quarters & 3];
        return new double[] {c * way[0] + s * way[2], way[1], -s * way[0] + c * way[2]};
    }

    /** Where the bar lies in the world, for an anvil whose first cell this is. */
    public static double[] bar(int x, int y, int z, int quarters) {
        final double[] from = turn(BAR, quarters);
        return new double[] {x + 0.5 + from[0], y + from[1], z + 0.5 + from[2]};
    }

    /** One blow for each second Hytale would take, less what a better bench saves. */
    public static int blows(double seconds, double saved) {
        final double left = seconds * (1 - Math.max(0, Math.min(saved, 1)));
        return Double.isFinite(left) ? (int) Math.max(1, Math.min(Math.round(left), 10)) : 1;
    }
}
