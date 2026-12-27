package dev.hytalevr.plugin;

import static org.junit.jupiter.api.Assertions.assertArrayEquals;
import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertNotNull;
import static org.junit.jupiter.api.Assertions.assertNull;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.util.Random;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import org.junit.jupiter.api.Test;

/** In the player model's axes: +y up, +z ahead, the right hand at -x, 64 a block. */
class ArmPosesTest {
    /** How R-Arm is turned in Characters/Player.blockymodel. */
    private static final double[] REST = {0.003, -0.061, -0.044, 0.997};
    private static final double[] DOWN = {0, -1, 0}, AHEAD = {0, 0, 1};

    private static double[] turnOf(String file, String part) {
        final Matcher found = Pattern.compile("\"" + part + "\".*?\"x\":([-\\d.]+),\"y\":([-\\d.]+),\"z\":([-\\d.]+),\"w\":([-\\d.]+)")
                .matcher(file);
        assertTrue(found.find(), part);
        final double[] q = new double[4];
        for (int i = 0; i < 4; i++) q[i] = Double.parseDouble(found.group(i + 1));
        return q;
    }

    /** Where the game puts the palm from the shoulder when it plays this file. */
    private static double[] played(String file, boolean right) {
        final String side = right ? "R" : "L";
        final double[] rest = right ? REST : ArmPoses.mirror(REST);
        final double[] upper = ArmPoses.multiply(rest, turnOf(file, side + "-Arm"));
        final double[] elbow = {right ? -1 : 1, -18, -1}, palm = {0, -21, 1};
        return ArmPoses.add(ArmPoses.rotate(upper, elbow),
                ArmPoses.rotate(ArmPoses.multiply(upper, turnOf(file, side + "-Forearm")), palm));
    }

    @Test
    void theFilesPutEachPalmInItsPlace() {
        for (int i = 0; i < ArmPoses.ARMS.size(); i++) {
            final double[] place = ArmPoses.ARMS.get(i).palm();
            assertArrayEquals(place, played(ArmPoses.armFile(true, i), true), 0.1);
            assertArrayEquals(ArmPoses.mirrorPoint(place), played(ArmPoses.armFile(false, i), false), 0.1);
        }
    }

    @Test
    void someArmIsNearWhereverAHandIs() {
        final Random random = new Random(1);
        double off = 0;
        final int tries = 2000;
        for (int i = 0; i < tries; i++) {
            // In front of the body, from the hip to over the head.
            final double[] hand = {-0.6 + random.nextDouble() * 0.7, -0.7 + random.nextDouble() * 0.9,
                    0.15 + random.nextDouble() * 0.4};
            final double[] palm = ArmPoses.fromShoulder(hand);
            final double[] posed = ArmPoses.ARMS.get(ArmPoses.nearestArm(palm, -1)).palm();
            off += ArmPoses.length(ArmPoses.add(palm, ArmPoses.scale(posed, -1))) / tries;
        }
        assertTrue(off < 5, "off by " + off + " units");
    }

    @Test
    void theHandTurnsLikeTheRealOne() {
        // A straight arm ahead with the thumb up, like offering a handshake.
        final int arm = ArmPoses.nearestArm(ArmPoses.fromShoulder(new double[] {-0.2, -0.26, 0.5}), -1);
        final double[] up = {0, 1, 0};
        final int wrist = ArmPoses.nearestWrist(arm, AHEAD, up, -1);
        final double[] hand = ArmPoses.multiply(ArmPoses.ARMS.get(arm).hand(), ArmPoses.WRISTS.get(wrist));
        final double close = Math.cos(Math.toRadians(25));
        assertTrue(ArmPoses.dot(ArmPoses.rotate(hand, DOWN), AHEAD) > close, "fingers ahead");
        assertTrue(ArmPoses.dot(ArmPoses.rotate(hand, AHEAD), up) > close, "thumb up");
    }

    @Test
    void aStillHandDoesntFlicker() {
        final double[] a = ArmPoses.ARMS.get(40).palm();
        double[] b = null;
        for (ArmPoses.Arm arm : ArmPoses.ARMS) {
            final double apart = ArmPoses.length(ArmPoses.add(arm.palm(), ArmPoses.scale(a, -1)));
            if (apart > 1 && apart < 12) b = arm.palm();
        }
        assertNotNull(b);
        int now = 40;
        for (double t : new double[] {0.48, 0.52, 0.49, 0.53}) {
            now = ArmPoses.nearestArm(ArmPoses.add(ArmPoses.scale(a, 1 - t), ArmPoses.scale(b, t)), now);
            assertEquals(40, now);
        }
        assertTrue(ArmPoses.nearestArm(b, now) != 40);
    }

    @Test
    void theModelsAxesGoWithTheBody() {
        // Facing the server's -Z, your right is +X, and the model's right is -x.
        assertArrayEquals(new double[] {-1, 2, 3}, ArmPoses.toModel(new double[] {1, 2, -3}, new double[] {0, 0, -1}), 1e-9);
        // Facing +X, your right is +Z.
        assertArrayEquals(new double[] {-1, 2, 3}, ArmPoses.toModel(new double[] {3, 2, 1}, new double[] {1, 0, 0}), 1e-9);
    }

    @Test
    void readsBodyLines() {
        final BodyMessage both = BodyMessage.parse("BODY 3 0 0 -1 -0.2 -0.3 -0.4 0 0 -2 0 1 0 0.2 -0.3 -0.4 0 0 -1 0 1 0");
        assertNotNull(both);
        assertArrayEquals(new double[] {-0.2, -0.3, -0.4}, both.left().palm(), 1e-9);
        assertArrayEquals(new double[] {0, 0, -1}, both.left().fingers(), 1e-9);
        assertArrayEquals(new double[] {0.2, -0.3, -0.4}, both.right().palm(), 1e-9);
        // An untracked hand is sent as zeros.
        final BodyMessage right = BodyMessage.parse("BODY 2 0 0 -1 0 0 0 0 0 0 0 0 0 0.2 -0.3 -0.4 0 0 -1 0 1 0");
        assertNotNull(right);
        assertNull(right.left());
        assertNotNull(right.right());
        assertNotNull(BodyMessage.parse("BODY 0 0 0 -1" + " 0".repeat(18)));
        assertNull(BodyMessage.parse("BODY 1 0 0 -1" + " 0".repeat(18)));
        assertNull(BodyMessage.parse("BODY 3 0 0 -1"));
        assertNull(BodyMessage.parse("BODY 1 0 0 -1 nan" + " 0".repeat(17)));
        assertNull(BodyMessage.parse("BODY 1 0 0 -1 9 0 0 0 0 -1 0 1 0" + " 0".repeat(9)));
    }
}
