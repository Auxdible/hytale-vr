package dev.hytalevr.plugin;

import java.util.Arrays;

/**
 * Follows one hand with the still poses of {@link ArmPoses}. A game blends
 * from wherever the arm is to the pose it's told, so where the arm goes in
 * between counts more than the poses do. This keeps track of that, tries what
 * each near pose would do next at each blend time, and picks what stays
 * nearest to the way the hand went a moment ago. The arm trails the hand by
 * that moment, and moves evenly instead of stopping at every pose.
 */
final class ArmPlan {
    /** How long a blend takes: quick for a swing, slow for a slow hand, seconds. */
    static final double[] BLENDS = {0.12, 0.4};
    /** A server tick, and how many of them the arm trails. */
    private static final double STEP = 1.0 / 30;
    private static final int BEHIND = 3;
    /** Poses tried. */
    private static final int NEAR = 12;
    /** What a change has to win, in square units over the steps. */
    private static final double CHANGE = 5;
    /** A hand that went less than this in those ticks is still, and then a pose has to be this much nearer, units. */
    private static final double STILL = 0.7, NEARER = 1.2;

    /** The arm on its way to a pose. */
    private record Way(double[] upper, double[] fore, int pose, int blend, double start) {
        double[][] at(double time) {
            final double part = Math.clamp((time - start) / BLENDS[blend], 0, 1);
            final double eased = part * part * (3 - 2 * part);
            final ArmPoses.Arm to = ArmPoses.ARMS.get(pose);
            return new double[][] {ArmPoses.between(upper, to.upper(), eased), ArmPoses.between(fore, to.fore(), eased)};
        }

        double[] palm(double time) {
            final double[][] arm = at(time);
            return ArmPoses.palmOf(arm[0], arm[1]);
        }
    }

    private Way way;
    /** Where the hand was in the last ticks, the oldest first. */
    private final double[][] went = new double[BEHIND + 1][];

    /** Takes where the palm is from the shoulder now, once a tick. {@code time} is in seconds. */
    void follow(double[] palm, double time) {
        if (way == null) {
            final int pose = ArmPoses.nearestArm(palm);
            final ArmPoses.Arm arm = ArmPoses.ARMS.get(pose);
            way = new Way(arm.upper(), arm.fore(), pose, 0, time);
            Arrays.fill(went, palm);
            return;
        }
        System.arraycopy(went, 1, went, 0, BEHIND);
        went[BEHIND] = palm;
        final double[][] from = way.at(time);
        if (ArmPoses.length(minus(palm, went[0])) < STILL) {
            // Going back and forth between two poses would come nearer, but tremble.
            final int pose = ArmPoses.nearestArm(palm);
            if (off(way.pose(), palm) > off(pose, palm) + NEARER) {
                way = new Way(from[0], from[1], pose, BLENDS.length - 1, time);
            }
            return;
        }
        final double[] start = ArmPoses.palmOf(from[0], from[1]);
        Way best = way;
        double least = cost(way, start, time);
        for (int pose : near(palm)) {
            if (pose == way.pose()) continue;
            for (int blend = 0; blend < BLENDS.length; blend++) {
                final Way other = new Way(from[0], from[1], pose, blend, time);
                final double cost = CHANGE + cost(other, start, time);
                if (cost < least) {
                    least = cost;
                    best = other;
                }
            }
        }
        way = best;
    }

    /** How far this strays from the hand's way in the next ticks, in place and a little in speed. */
    private double cost(Way way, double[] start, double time) {
        double cost = 0;
        double[] before = start;
        for (int i = 1; i <= BEHIND; i++) {
            final double[] at = way.palm(time + i * STEP);
            cost += squared(at, went[i]);
            final double[] speed = minus(minus(at, before), minus(went[i], went[i - 1]));
            cost += 1.8 * ArmPoses.dot(speed, speed);
            before = at;
        }
        return cost;
    }

    /** The poses nearest to the hand or to where it's going. */
    private int[] near(double[] palm) {
        final double[] ahead = ArmPoses.add(palm, ArmPoses.scale(minus(palm, went[0]), 0.7));
        final int[] poses = new int[NEAR];
        final double[] off = new double[NEAR];
        Arrays.fill(off, Double.MAX_VALUE);
        for (int i = 0; i < ArmPoses.ARMS.size(); i++) {
            final double[] at = ArmPoses.ARMS.get(i).palm();
            final double apart = Math.min(squared(at, palm), squared(at, ahead));
            int place = NEAR;
            while (place > 0 && off[place - 1] > apart) place--;
            if (place == NEAR) continue;
            System.arraycopy(off, place, off, place + 1, NEAR - 1 - place);
            System.arraycopy(poses, place, poses, place + 1, NEAR - 1 - place);
            off[place] = apart;
            poses[place] = i;
        }
        return poses;
    }

    private static double off(int pose, double[] palm) {
        return ArmPoses.length(minus(ArmPoses.ARMS.get(pose).palm(), palm));
    }

    private static double[] minus(double[] a, double[] b) {
        return new double[] {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
    }

    private static double squared(double[] a, double[] b) {
        final double[] apart = minus(a, b);
        return ArmPoses.dot(apart, apart);
    }

    /** The hand is gone; the next one starts anew. */
    void stop() {
        way = null;
    }

    /** The pose to play, or -1 for none. */
    int pose() {
        return way != null ? way.pose() : -1;
    }

    /** Which of {@link #BLENDS} to play it with. */
    int blend() {
        return way != null ? way.blend() : 0;
    }

    /** Where the palm shows from the shoulder. */
    double[] palm(double time) {
        return way.palm(time);
    }

    /** How the arm turns a straight wrist's hand. */
    double[] hand(double time) {
        final double[][] arm = way.at(time);
        return ArmPoses.multiply(arm[0], arm[1]);
    }
}
