package dev.hytalevr.plugin;

import java.util.List;

/** Engine-independent sums for crafting by hand: where a bench's parts are, and how many blows something takes. */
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

    /**
     * Where the work is done at a bench, in the world, and the room it takes
     * around that, along its length (x) and toward you (z), and down to its foot.
     */
    record Spot(double[] at, double x0, double x1, double z0, double z1, double tall) {}

    /** The anvil with its forge, around where the bar lies. */
    static Spot anvil(int x, int y, int z, int quarters) {
        return new Spot(bar(x, y, z, quarters), -0.4, 2, -0.8, 0.45, 1);
    }

    /** A top higher than this is a back wall or a chimney, not a table, in blocks. */
    private static final double TABLE = 1.35;
    /** Work is no lower than this, over a campfire for one. */
    private static final double KNEE = 0.7;

    /**
     * Any other bench, from its boxes in the world: on its top, in the middle of
     * the half nearer to you. One too tall for that, like a furnace, is worked
     * just in front of it.
     */
    static Spot spot(List<double[]> boxes, double y, int quarters) {
        final double[] front = turn(FRONT, quarters), along = turn(ALONG, quarters);
        final double[] low = {1e9, 1e9, 1e9}, high = {-1e9, -1e9, -1e9};
        for (double[] box : boxes)
            for (int i = 0; i < 3; i++) {
                low[i] = Math.min(low[i], box[i]);
                high[i] = Math.max(high[i], box[i + 3]);
            }
        if (boxes.isEmpty()) return null;
        final double wide = Math.abs(along[0]) * (high[0] - low[0]) / 2 + Math.abs(along[2]) * (high[2] - low[2]) / 2;
        final double deep = Math.abs(front[0]) * (high[0] - low[0]) / 2 + Math.abs(front[2]) * (high[2] - low[2]) / 2;
        final double cx = (low[0] + high[0]) / 2, cz = (low[2] + high[2]) / 2;
        double out = 0.4 * deep, top = -1;
        for (double[] box : boxes) {
            final double px = cx + front[0] * out, pz = cz + front[2] * out;
            if (px >= box[0] && px <= box[3] && pz >= box[2] && pz <= box[5] && box[4] - y <= TABLE)
                top = Math.max(top, box[4] - y);
            else if (px >= box[0] && px <= box[3] && pz >= box[2] && pz <= box[5]) top = Double.POSITIVE_INFINITY;
        }
        double tall = Math.max(top, KNEE);
        if (top < 0 || Double.isInfinite(top)) {
            out = deep + 0.05;
            tall = 1;
        }
        return new Spot(new double[] {cx + front[0] * out, y + tall, cz + front[2] * out}, -wide, wide, -deep - out,
                deep - out, tall);
    }

    /** How far a look passes from a place, in blocks; behind you it's as far as the place is. */
    static double aside(double[] eye, double[] way, double[] at) {
        final double[] to = {at[0] - eye[0], at[1] - eye[1], at[2] - eye[2]};
        final double ahead = Math.max(0, to[0] * way[0] + to[1] * way[1] + to[2] * way[2]);
        return Math.sqrt(Math.pow(to[0] - way[0] * ahead, 2) + Math.pow(to[1] - way[1] * ahead, 2)
                + Math.pow(to[2] - way[2] * ahead, 2));
    }

    /** How many to make next: 1, 5, 10, then as many as there's material for, and 1 again. */
    static int amount(int now, int most) {
        for (int next : new int[] {5, 10}) if (now < next && next < most) return next;
        return now < most ? most : 1;
    }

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
