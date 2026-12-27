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
    /** How far below the eye the hand has pulled before it goes over a ledge. */
    static final double OVER = 0.45;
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
     * Where the feet go when a pull takes you over the ledge you're holding, or
     * null while it doesn't: the hand isn't down at your chest yet, there's no
     * top near it, or no room to get up and stand there.
     */
    static double[] over(double[] feet, double[] eye, double[] anchor, List<double[]> solid) {
        if (eye[1] - anchor[1] < OVER) return null;
        double x = anchor[0] - feet[0], z = anchor[2] - feet[2];
        final double flat = Math.sqrt(x * x + z * z);
        if (flat < 0.05) return null;
        x /= flat;
        z /= flat;
        // A little past the hand, so your whole body is on it.
        final double[] spot = {anchor[0] + x * 0.35, 0, anchor[2] + z * 0.35};
        double top = Double.NEGATIVE_INFINITY;
        for (double[] box : solid) {
            if (spot[0] <= box[0] || spot[0] >= box[3] || spot[2] <= box[2] || spot[2] >= box[5]) continue;
            if (box[4] >= anchor[1] - 0.4 && box[4] <= anchor[1] + 0.35) top = Math.max(top, box[4]);
        }
        if (top <= feet[1] + 0.05) return null;  // none, or you're up there already
        spot[1] = top;
        final double[] above = {feet[0], top, feet[2]};
        // From where you hang up to the ledge's height, across, and standing there.
        // Your body may touch the wall you hang on, so going up it's a bit slimmer.
        final double[] rise = body(feet, HALF - 0.08);
        rise[1] = Math.max(rise[4], top) - 0.01;
        rise[4] = top + HEIGHT;
        if (hits(rise, solid)) return null;
        for (int i = 1; i <= 4; i++) {
            final double t = i / 4.0;
            if (hits(body(new double[] {above[0] + (spot[0] - above[0]) * t, top + 0.02,
                    above[2] + (spot[2] - above[2]) * t}, HALF - 0.08), solid)) return null;
        }
        return spot;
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
