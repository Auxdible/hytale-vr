package dev.hytalevr.plugin;

import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * Poses of Hytale's player model for a VR player's arms. Hytale has no way to
 * turn single bones of a player, but every client plays the animations of a
 * model, blending from one to the next. So this makes a small still animation
 * for each place a hand can be, and for each way the right hand can turn, and
 * picks the nearest.
 *
 * <p>Everything here is in the player model's axes and units (64 a block): +y
 * up, +z ahead, the right hand at -x. Quaternions are {x, y, z, w}. The left
 * arm is the right one mirrored.
 */
final class ArmPoses {
    static final int UNITS = 64;

    // Characters/Player.blockymodel, the arm hanging from the shoulder. A part
    // sits relative to the middle of its parent's shape.
    /** How the upper arm is turned in the model, before any animation. */
    private static final double[] REST = normal(new double[] {0.003, -0.061, -0.044, 0.997});
    /** From the shoulder to the elbow, in the upper arm's axes. */
    private static final double[] UPPER = {-1, -18, -1};
    /** From the elbow to the palm, in the forearm's axes. */
    private static final double[] FORE = {0, -21, 1};
    private static final double[] STRAIGHT = {0, 0, 0, 1};

    /** Where a person's right shoulder is from their headset, meters. */
    private static final double[] SHOULDER = {-0.21, -0.26, -0.1};
    /** Model units for a meter of reach, so a person's straight arm is the model's straight arm. */
    private static final double UNITS_A_METER = 62;
    /** The nearest and farthest a palm can be from the shoulder. */
    static final double NEAREST = 9, FARTHEST = 38.5;
    /** Between places next to each other. */
    private static final double SPACING = 8;
    /** How much nearer another wrist must be to change to it, so a still hand doesn't flicker between two. */
    private static final double STAY_ANGLE = Math.toRadians(3);
    /** Ways to turn a hand over the whole ball of turns, and how far from straight a wrist goes. */
    private static final int TURNS = 600;
    private static final double MOST_TURN = Math.toRadians(125);

    /** A place for the palm from the shoulder, and how the arm gets there. */
    record Arm(double[] palm, double[] upper, double[] fore) {
        /** How a straight wrist's hand is turned. */
        double[] hand() {
            return multiply(upper, fore);
        }
    }

    static final List<Arm> ARMS = arms();
    /** How the right hand turns on its forearm. */
    static final List<double[]> WRISTS = wrists();

    static final String STILL = "HytaleVR_Still";
    /** Hytale's attacks, hurts and steps twist these, and with them the head and arms. */
    private static final String TORSO =
            node("Belly", STRAIGHT) + "," + node("Chest", STRAIGHT) + "," + node("Head", STRAIGHT);

    private ArmPoses() {}

    /** Whether a palm can be there without being in the body. */
    private static boolean reachable(double x, double y, double z) {
        final double length = Math.sqrt(x * x + y * y + z * z);
        if (length < NEAREST || length > FARTHEST + SPACING * 0.45) return false;
        if (x > 28 || z < -26) return false;                   // around the other shoulder or the back
        if (x > 3 && z < 11) return false;                     // the chest and what's behind it
        return !(x > -3 && y > 4 && z < 6);                    // the head
    }

    private static List<Arm> arms() {
        final List<Arm> arms = new ArrayList<>();
        // Points of a cubic grid and the middles of its cubes cover space evenly.
        final double step = SPACING * 2 / Math.sqrt(3);
        for (int ix = -6; ix <= 6; ix++) {
            for (int iy = -6; iy <= 6; iy++) {
                for (int iz = -6; iz <= 6; iz++) {
                    for (double half : new double[] {0, 0.5}) {
                        final double[] at = {(ix + half) * step, (iy + half) * step, (iz + half) * step};
                        if (reachable(at[0], at[1], at[2])) arms.add(reach(at));
                    }
                }
            }
        }
        return List.copyOf(arms);
    }

    private static List<double[]> wrists() {
        final List<double[]> wrists = new ArrayList<>();
        wrists.add(STRAIGHT);
        // Super-Fibonacci spirals (Alexa, 2022) spread turns evenly.
        final double psi = 1.533751168755204288118041;
        for (int i = 0; i < TURNS; i++) {
            final double s = i + 0.5, t = s / TURNS, d = 2 * Math.PI * s;
            final double r = Math.sqrt(t), R = Math.sqrt(1 - t), a = d / Math.sqrt(2), b = d / psi;
            final double[] q = {r * Math.sin(a), r * Math.cos(a), R * Math.sin(b), R * Math.cos(b)};
            if (2 * Math.acos(Math.min(1, Math.abs(q[3]))) <= MOST_TURN) wrists.add(q);
        }
        return List.copyOf(wrists);
    }

    /** Bends the elbow and turns the upper arm so the palm gets as near as it can. */
    static Arm reach(double[] wanted) {
        final double length = length(wanted);
        final double far = Math.clamp(length, NEAREST, FARTHEST);
        // The elbow only bends one way; the more, the nearer the palm.
        double open = 0, shut = Math.toRadians(170);
        for (int i = 0; i < 40; i++) {
            final double middle = (open + shut) / 2;
            if (length(add(UPPER, rotate(bend(middle), FORE))) > far) open = middle;
            else shut = middle;
        }
        final double[] fore = bend(open);
        final double[] hand = add(UPPER, rotate(fore, FORE));
        final double[] ahead = scale(wanted, 1 / length);
        // Elbows hang down, out to the side and a little back.
        final double[][] from = frame(hand, UPPER), to = frame(ahead, new double[] {-0.55, -1, -0.45});
        final double[] upper = fromFrames(from, to);
        return new Arm(scale(ahead, far), upper, fore);
    }

    private static double[] bend(double angle) {
        return new double[] {-Math.sin(angle / 2), 0, 0, Math.cos(angle / 2)};
    }

    /** A server direction or offset in the model's axes, for a body that faces {@code ahead} (level, length 1). */
    static double[] toModel(double[] v, double[] ahead) {
        return new double[] {v[0] * ahead[2] - v[2] * ahead[0], v[1], v[0] * ahead[0] + v[2] * ahead[2]};
    }

    /** Where a palm is from the shoulder. {@code fromHead} is in meters in the model's axes, mirrored for a left hand. */
    static double[] fromShoulder(double[] fromHead) {
        final double[] at = new double[3];
        for (int i = 0; i < 3; i++) at[i] = (fromHead[i] - SHOULDER[i]) * UNITS_A_METER;
        final double length = length(at);
        if (length < 1e-6) return new double[] {0, 0, NEAREST};
        return length > FARTHEST ? scale(at, FARTHEST / length) : at;
    }

    /** The arm that puts the palm nearest. */
    static int nearestArm(double[] palm) {
        int best = 0;
        double least = Double.MAX_VALUE;
        for (int i = 0; i < ARMS.size(); i++) {
            final double off = length(add(ARMS.get(i).palm(), scale(palm, -1)));
            if (off < least) {
                least = off;
                best = i;
            }
        }
        return best;
    }

    /** Where an arm turned this way has its palm, from the shoulder. */
    static double[] palmOf(double[] upper, double[] fore) {
        return add(rotate(upper, UPPER), rotate(multiply(upper, fore), FORE));
    }

    /** The wrist that turns the right hand most like this at the end of an arm that turns it like {@code arm}. */
    static int nearestWrist(double[] arm, double[] fingers, double[] thumb, int now) {
        final double[] hand = handTurn(fingers, thumb);
        if (hand == null) return 0;
        final double[] turn = multiply(conjugate(arm), hand);
        int best = 0;
        double least = Double.MAX_VALUE;
        for (int i = 0; i < WRISTS.size(); i++) {
            final double off = angle(WRISTS.get(i), turn);
            if (off < least) {
                least = off;
                best = i;
            }
        }
        return now >= 0 && angle(WRISTS.get(now), turn) < least + STAY_ANGLE ? now : best;
    }

    /** How a hand is turned whose fingers and thumb side point these ways: in the model, down and ahead. */
    static double[] handTurn(double[] fingers, double[] thumb) {
        final double[] up = scale(fingers, -1);
        final double[] ahead = add(thumb, scale(up, -dot(thumb, up)));
        if (length(ahead) < 1e-3) return null;
        return fromFrames(new double[][] {{0, 1, 0}, {0, 0, 1}, {1, 0, 0}}, frame(up, ahead));
    }

    static String armName(boolean right, int arm) {
        return (right ? "HytaleVR_R" : "HytaleVR_L") + arm;
    }

    static String wristName(int wrist) {
        return "HytaleVR_W" + wrist;
    }

    static String path(String name) {
        return "Characters/Animations/HytaleVR/" + name + ".blockyanim";
    }

    /** A still animation, as a .blockyanim file. */
    static String armFile(boolean right, int arm) {
        final Arm pose = ARMS.get(arm);
        // The game adds an animation's turn to the one the model has already.
        final double[] upper = multiply(conjugate(REST), pose.upper());
        final String side = right ? "R" : "L";
        final String nodes = node(side + "-Arm", right ? upper : mirror(upper)) + ","
                + node(side + "-Forearm", right ? pose.fore() : mirror(pose.fore()));
        // The left hand has no turns of its own, but Hytale would swing it.
        return file(right ? nodes + "," + TORSO : nodes + "," + node("L-Hand", STRAIGHT));
    }

    /** Holds the body still while no arm does. */
    static String stillFile() {
        return file(TORSO);
    }

    static String wristFile(int wrist) {
        return file(node("R-Hand", WRISTS.get(wrist)));
    }

    private static String file(String nodes) {
        return "{\"formatVersion\":1,\"duration\":60,\"holdLastKeyframe\":true,\"nodeAnimations\":{" + nodes + "}}";
    }

    private static String node(String name, double[] q) {
        return String.format(Locale.ROOT, "\"%s\":{\"position\":[],\"orientation\":[{\"time\":0,\"delta\":"
                + "{\"x\":%.5f,\"y\":%.5f,\"z\":%.5f,\"w\":%.5f},\"interpolationType\":\"smooth\"}],"
                + "\"shapeStretch\":[],\"shapeVisible\":[],\"shapeUvOffset\":[]}", name, q[0], q[1], q[2], q[3]);
    }

    /** Left for right. */
    static double[] mirrorPoint(double[] v) {
        return new double[] {-v[0], v[1], v[2]};
    }

    static double[] mirror(double[] q) {
        return new double[] {q[0], -q[1], -q[2], q[3]};
    }

    /** Three axes at right angles: along the first, the second as far as it's across, and across both. */
    private static double[][] frame(double[] along, double[] toward) {
        final double[] a = scale(along, 1 / length(along));
        double[] b = add(toward, scale(a, -dot(toward, a)));
        if (length(b) < 1e-4) b = add(new double[] {0, 0, 1}, scale(a, -a[2]));
        b = scale(b, 1 / length(b));
        return new double[][] {a, b, cross(a, b)};
    }

    /** The turn that brings one frame onto another. */
    private static double[] fromFrames(double[][] from, double[][] to) {
        final double[][] m = new double[3][3];
        for (int r = 0; r < 3; r++) {
            for (int c = 0; c < 3; c++) {
                for (int k = 0; k < 3; k++) m[r][c] += to[k][r] * from[k][c];
            }
        }
        final double w = Math.sqrt(Math.max(0, 1 + m[0][0] + m[1][1] + m[2][2])) / 2;
        final double x = Math.sqrt(Math.max(0, 1 + m[0][0] - m[1][1] - m[2][2])) / 2;
        final double y = Math.sqrt(Math.max(0, 1 - m[0][0] + m[1][1] - m[2][2])) / 2;
        final double z = Math.sqrt(Math.max(0, 1 - m[0][0] - m[1][1] + m[2][2])) / 2;
        // Work from the largest, so none of this divides by nearly nothing.
        if (w >= x && w >= y && w >= z) {
            return normal(new double[] {(m[2][1] - m[1][2]) / (4 * w), (m[0][2] - m[2][0]) / (4 * w),
                    (m[1][0] - m[0][1]) / (4 * w), w});
        }
        if (x >= y && x >= z) {
            return normal(new double[] {x, (m[0][1] + m[1][0]) / (4 * x), (m[0][2] + m[2][0]) / (4 * x),
                    (m[2][1] - m[1][2]) / (4 * x)});
        }
        if (y >= z) {
            return normal(new double[] {(m[0][1] + m[1][0]) / (4 * y), y, (m[1][2] + m[2][1]) / (4 * y),
                    (m[0][2] - m[2][0]) / (4 * y)});
        }
        return normal(new double[] {(m[0][2] + m[2][0]) / (4 * z), (m[1][2] + m[2][1]) / (4 * z), z,
                (m[1][0] - m[0][1]) / (4 * z)});
    }

    static double[] multiply(double[] a, double[] b) {
        return new double[] {
                a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1],
                a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
                a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3],
                a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
    }

    static double[] conjugate(double[] q) {
        return new double[] {-q[0], -q[1], -q[2], q[3]};
    }

    static double[] rotate(double[] q, double[] v) {
        final double[] r = multiply(multiply(q, new double[] {v[0], v[1], v[2], 0}), conjugate(q));
        return new double[] {r[0], r[1], r[2]};
    }

    /** Part of the way from one turn to another, along the shorter way. */
    static double[] between(double[] a, double[] b, double part) {
        final double same = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
        final double angle = Math.acos(Math.min(1, Math.abs(same)));
        double of = 1 - part, to = part;
        if (angle > 0.01) {
            of = Math.sin(of * angle) / Math.sin(angle);
            to = Math.sin(to * angle) / Math.sin(angle);
        }
        if (same < 0) to = -to;
        return normal(new double[] {of * a[0] + to * b[0], of * a[1] + to * b[1], of * a[2] + to * b[2],
                of * a[3] + to * b[3]});
    }

    /** How far apart two turns are. */
    static double angle(double[] a, double[] b) {
        return 2 * Math.acos(Math.min(1, Math.abs(a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3])));
    }

    private static double[] normal(double[] q) {
        final double length = Math.sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
        return new double[] {q[0] / length, q[1] / length, q[2] / length, q[3] / length};
    }

    static double[] add(double[] a, double[] b) {
        return new double[] {a[0] + b[0], a[1] + b[1], a[2] + b[2]};
    }

    static double[] scale(double[] v, double by) {
        return new double[] {v[0] * by, v[1] * by, v[2] * by};
    }

    static double dot(double[] a, double[] b) {
        return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    }

    private static double[] cross(double[] a, double[] b) {
        return new double[] {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    }

    static double length(double[] v) {
        return Math.sqrt(dot(v, v));
    }
}
