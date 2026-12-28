package dev.hytalevr.plugin;

import java.util.List;

/**
 * Engine-independent climbing and swimming: how fast to move the player so the
 * hand stays where it took hold, when a pull goes over a ledge, and what a
 * swim stroke adds. Distances in blocks, speeds in blocks a second. Boxes are
 * {minX, minY, minZ, maxX, maxY, maxZ}.
 */
public final class ClimbMath {
    /** How near a palm has to be to a block to hold it; ladders and vines are thin, so from further. */
    static final double TOUCH = 0.12, TOUCH_LADDER = 0.25;
    /** Fastest your hands move you. */
    static final double MAX_SPEED = 10;
    /**
     * How far your other hand may have drifted off its hold while this one
     * pulled, and still have it when this one lets go.
     */
    static final double HANDOVER = 0.6;
    /** Fastest you leave the wall when you let go: about a jump's height, straight up. */
    static final double MAX_FLING = 8;
    /** Further from its hold than this, the hand has lost it. */
    static final double LOST = 1.25;
    /** Fastest that strokes make you swim. Hytale's own swimming is about 3.3. */
    static final double MAX_SWIM = 7;
    /** Upward for a swimmer, against Hytale's sinking (1.35 a second), and for how long a stroke does that. */
    static final double FLOAT = 1.2, FLOAT_SECONDS = 1.5;
    /** How much of a stroke's speed is left after each of Hytale's 60 steps a second. */
    static final double GLIDE = 0.965;
    /** Upward while you hang: what gravity takes off on average between two messages. */
    static final double LIFT = 0.5;
    /** The body stops short of what it would run into within this many seconds. */
    static final double AHEAD = 0.07;
    /** The player's body: half its width, and its height. */
    static final double HALF = 0.3, HEIGHT = 1.8;
    /** How far your eyes are above a ledge when a pull takes you over it, and when letting go there does. */
    static final double OVER = 0.15, OVER_LET_GO = -0.05;
    /** How far you have to have pulled yourself up first, so that only touching a low block doesn't. */
    static final double PULLED = 0.15;
    /** How far a ledge's top may be above the hand that holds its side. */
    static final double TOP_ABOVE = 0.6;
    /** The most your view is taken to be ahead of the player's own eye. */
    static final double LEAD = 0.6;
    static final double UP_SPEED = 5.5, IN_SPEED = 4.5;

    private ClimbMath() {}

    /** How far a point is from the nearest box, or infinity for none. */
    static double nearest(double[] point, List<double[]> boxes) {
        double best = Double.POSITIVE_INFINITY;
        for (double[] box : boxes) best = Math.min(best, HeadSpace.distance(point, box));
        return best;
    }

    /** The nearest point of the boxes within reach of a point, itself when it's in one, or null. */
    static double[] grasp(double[] point, List<double[]> boxes, double reach) {
        double[] best = null;
        double most = reach;
        for (double[] box : boxes) {
            final double apart = HeadSpace.distance(point, box);
            if (apart > most) continue;
            most = apart;
            best = new double[3];
            for (int i = 0; i < 3; i++) best[i] = Math.max(box[i], Math.min(box[i + 3], point[i]));
        }
        return best;
    }

    /** The speed the mod asks for while a hand holds on, or null when the hand is too far from its hold. */
    static double[] hold(double[] anchor, double[] hand, double[] speed) {
        double apart = 0;
        for (int i = 0; i < 3; i++) apart += (anchor[i] - hand[i]) * (anchor[i] - hand[i]);
        return Math.sqrt(apart) > LOST ? null : limit(speed, MAX_SPEED);
    }

    /** The speed you leave with on letting go: the way your hand was pulling you. */
    static double[] fling(double[] speed) {
        return limit(speed, MAX_FLING);
    }

    /**
     * The speed without what would push the body into a wall. You pull yourself
     * at the wall you hang on all the time, and that must not keep you from
     * going along it. Each axis on its own, so the rest stays.
     */
    static double[] along(double[] feet, double[] speed, List<double[]> solid) {
        final double[] free = speed.clone();
        // A bit slimmer than the player, so what it only touches doesn't count.
        final double[] low = {feet[0] - HALF + 0.03, feet[1] + 0.03, feet[2] - HALF + 0.03};
        final double[] high = {feet[0] + HALF - 0.03, feet[1] + HEIGHT - 0.03, feet[2] + HALF - 0.03};
        for (double[] box : solid) {
            for (int axis = 0; axis < 3; axis++) {
                final int b = (axis + 1) % 3, c = (axis + 2) % 3;
                if (low[b] >= box[b + 3] || high[b] <= box[b] || low[c] >= box[c + 3] || high[c] <= box[c]) continue;
                if (speed[axis] > 0 && high[axis] <= box[axis]) {
                    free[axis] = Math.min(free[axis], Math.max(0, box[axis] - high[axis] - 0.03) / AHEAD);
                } else if (speed[axis] < 0 && low[axis] >= box[axis + 3]) {
                    free[axis] = Math.max(free[axis], -Math.max(0, low[axis] - box[axis + 3] - 0.03) / AHEAD);
                }
            }
        }
        return free;
    }

    /**
     * What to add to the upward speed that keeps a swimmer from sinking, given
     * what's left of it. None when their strokes take them down.
     */
    static double afloat(double lift, double sinceStroke, double strokesUp) {
        if (sinceStroke > FLOAT_SECONDS || strokesUp < -0.3) return 0;
        return Math.max(0, FLOAT - lift);
    }

    /** What's left of a stroke's speed after this many seconds. */
    static double[] glide(double[] speed, double seconds) {
        final double left = Math.pow(GLIDE, Math.max(0, seconds) * 60);
        return new double[] {speed[0] * left, speed[1] * left, speed[2] * left};
    }

    static double[] limit(double[] v, double most) {
        final double speed = Math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        if (speed <= most) return v;
        return new double[] {v[0] * most / speed, v[1] * most / speed, v[2] * most / speed};
    }

    /**
     * How high your eyes are for you. The view hangs from your hand and the
     * player comes after it, so while you pull it's ahead of the player's own
     * eye. The speed the mod asks for is five times what's left to catch up
     * (climb_speed in hand_moves.h), plus the pull itself.
     */
    static double eyeLevel(double eye, double askedUp) {
        return eye + Math.max(0, Math.min(LEAD, askedUp / 5));
    }

    /** Whether you're pulling yourself at the ledge: up, or in over it. */
    static boolean pulls(double[] feet, double[] anchor, double[] speed) {
        return speed[1] > 0.3 || toward(feet, anchor, speed) > 0.5;
    }

    /** Whether letting go like this is meant to drop you: pushed down or away from the ledge. */
    static boolean pushesOff(double[] feet, double[] anchor, double[] speed) {
        return speed[1] < -0.7 || toward(feet, anchor, speed) < -1;
    }

    private static double toward(double[] feet, double[] anchor, double[] speed) {
        final double x = anchor[0] - feet[0], z = anchor[2] - feet[2];
        return (speed[0] * x + speed[2] * z) / Math.max(0.05, Math.hypot(x, z));
    }

    /**
     * Where the feet go to get over the ledge you're holding, or null while they
     * can't: your eyes (at height level) aren't this far above it yet, there's
     * no top near the hand, or no room to get up and stand there. look is
     * where you face, for a hand that holds on beside you.
     */
    static double[] over(double[] feet, double level, double above, double[] look, double[] anchor, List<double[]> solid) {
        final double[] hand = flat(anchor[0] - feet[0], anchor[2] - feet[2]);
        double[] ahead = flat(look[0], look[2]);
        // Never over your shoulder, away from the hand.
        if (hand != null && ahead != null && hand[0] * ahead[0] + hand[1] * ahead[1] < 0) ahead = null;
        // A little past the hand is best, with your whole body on it.
        for (double past : new double[] {0.35, 0.15, 0.55}) {
            for (double[] way : new double[][] {hand, ahead}) {
                if (way == null) continue;
                final double[] spot = spot(feet, level - above, anchor, anchor[0] + way[0] * past,
                        anchor[2] + way[1] * past, solid);
                if (spot != null) return spot;
            }
        }
        return null;
    }

    private static double[] flat(double x, double z) {
        final double much = Math.hypot(x, z);
        return much < 0.05 ? null : new double[] {x / much, z / much};
    }

    /** The top of the ledge there, no higher than most, if the body can get up and stand on it, or null. */
    private static double[] spot(double[] feet, double most, double[] anchor, double x, double z, List<double[]> solid) {
        double top = Double.NEGATIVE_INFINITY;
        for (double[] box : solid) {
            if (x <= box[0] || x >= box[3] || z <= box[2] || z >= box[5]) continue;
            if (box[4] >= anchor[1] - 0.4 && box[4] <= anchor[1] + TOP_ABOVE) top = Math.max(top, box[4]);
        }
        if (top <= feet[1] + 0.05 || Math.max(top, anchor[1]) > most) return null;  // none, up there already, or too low yet
        // From where you hang up to the ledge's height, across, and standing there.
        // Your body may touch the wall you hang on, so going up it's a bit slimmer.
        final double[] rise = body(feet, HALF - 0.08);
        rise[1] = Math.max(rise[4], top) - 0.01;
        rise[4] = top + HEIGHT;
        if (hits(rise, solid)) return null;
        for (int i = 1; i <= 4; i++) {
            final double t = i / 4.0;
            if (hits(body(new double[] {feet[0] + (x - feet[0]) * t, top + 0.02, feet[2] + (z - feet[2]) * t},
                    HALF - 0.08), solid)) return null;
        }
        return new double[] {x, top, z};
    }

    /** The speed on the way over a ledge: up beside it, then onto it. Null once there. */
    static double[] overSpeed(double[] feet, double[] spot) {
        final double x = spot[0] - feet[0], z = spot[2] - feet[2], flat = Math.sqrt(x * x + z * z);
        final double up = spot[1] + 0.05 - feet[1];
        if (up > 0.03) return new double[] {0, UP_SPEED, 0};
        if (flat < 0.15) return null;
        final double speed = Math.min(IN_SPEED, 2 + flat * 6);
        return new double[] {x / flat * speed, 0.5, z / flat * speed};
    }

    /** What to add to the speed that strokes gave a swimmer for another one, so strokes alone never pass MAX_SWIM. */
    static double[] stroke(double[] speed, double[] push) {
        final double much = Math.sqrt(push[0] * push[0] + push[1] * push[1] + push[2] * push[2]);
        if (much < 0.01) return null;
        final double already = (speed[0] * push[0] + speed[1] * push[1] + speed[2] * push[2]) / much;
        final double add = Math.min(much, MAX_SWIM - already);
        if (add <= 0) return null;
        return new double[] {push[0] / much * add, push[1] / much * add, push[2] / much * add};
    }

    private static double[] body(double[] feet, double half) {
        return new double[] {feet[0] - half, feet[1], feet[2] - half, feet[0] + half, feet[1] + HEIGHT, feet[2] + half};
    }

    private static boolean hits(double[] a, List<double[]> boxes) {
        for (double[] b : boxes) {
            if (a[0] < b[3] && a[3] > b[0] && a[1] < b[4] && a[4] > b[1] && a[2] < b[5] && a[5] > b[2]) return true;
        }
        return false;
    }
}
