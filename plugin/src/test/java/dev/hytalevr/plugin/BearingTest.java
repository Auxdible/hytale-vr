package dev.hytalevr.plugin;

import static org.junit.jupiter.api.Assertions.assertArrayEquals;
import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertTrue;

import org.junit.jupiter.api.Test;

class BearingTest {
    private static final double TICK = 1.0 / 30;

    private static double rad(double degrees) {
        return Math.toRadians(degrees);
    }

    /** A head turned like Hytale turns a camera: yaw, then pitch, then roll. */
    private static double[] turned(double yaw, double pitch, double roll, double[] v) {
        final double[] z = {0, 0, Math.sin(roll / 2), Math.cos(roll / 2)};
        final double[] y = {0, Math.sin(yaw / 2), 0, Math.cos(yaw / 2)};
        return ArmPoses.rotate(y, ArmPoses.rotate(Bearing.about(pitch), ArmPoses.rotate(z, v)));
    }

    private static Bearing.Head head(double yaw, double pitch, double roll) {
        return Bearing.head(turned(yaw, pitch, roll, new double[] {0, 0, -1}), turned(yaw, pitch, roll, new double[] {0, 1, 0}));
    }

    @Test
    void readsTheHeadsTurn() {
        for (double yaw : new double[] {-170, -60, 0, 45, 120}) {
            for (double pitch : new double[] {-60, 0, 50}) {
                for (double roll : new double[] {-30, 0, 20}) {
                    final Bearing.Head head = head(rad(yaw), rad(pitch), rad(roll));
                    assertEquals(rad(yaw), head.yaw(), 1e-6);
                    assertEquals(rad(pitch), head.pitch(), 1e-6);
                    assertEquals(rad(roll), head.roll(), 1e-6);
                }
            }
        }
        // The top of the head to the left of -Z is -X.
        assertTrue(Bearing.head(new double[] {0, 0, -1}, RayMath.normalize(-0.3, 1, 0)).roll() > 0);
    }

    @Test
    void lookingStraightDownKeepsFacing() {
        for (double pitch : new double[] {-90, -89, -80, 88, 90}) {
            final Bearing.Head head = head(rad(40), rad(pitch), 0);
            assertEquals(rad(40), head.yaw(), rad(1));
            assertEquals(0, head.roll(), 1e-6);
        }
        assertArrayEquals(new double[] {-Math.sin(rad(40)), 0, -Math.cos(rad(40))}, Bearing.way(rad(40)), 1e-9);
    }

    @Test
    void aStandingBodyWaitsForTheHead() {
        final Bearing bearing = new Bearing();
        assertEquals(rad(170), bearing.turn(rad(170), 0, false, rad(45), TICK), 1e-6);
        // A glance hardly turns it, and a big turn takes it along, past 180 too.
        double yaw = 0;
        for (int i = 0; i < 10; i++) yaw = bearing.turn(rad(190), 0, false, rad(45), TICK);
        assertEquals(0, Bearing.wrap(yaw - rad(172.5)), rad(1.5));
        yaw = bearing.turn(rad(260), 0, false, rad(45), TICK);
        assertEquals(0, Bearing.wrap(yaw - rad(225)), 1e-6);
    }

    @Test
    void aWalkingBodyGoesWithTheStep() {
        final Bearing bearing = new Bearing();
        bearing.turn(0, 0, false, rad(45), TICK);
        double yaw = 0;
        for (int i = 0; i < 30; i++) yaw = bearing.turn(0, rad(40), true, rad(45), TICK);
        assertEquals(rad(40), yaw, rad(1));
        for (int i = 0; i < 30; i++) yaw = bearing.turn(0, rad(90), true, rad(45), TICK);
        assertEquals(rad(45), yaw, rad(1));
        assertEquals(rad(-120), bearing.follow(rad(-120)), 1e-9);
    }

    /** What HytaleClient.exe's own code gives for these looks (run on its own), in degrees. */
    @Test
    void turnsTheTorsoAndShouldersLikeHytale() {
        final Bearing.Item sword = new Bearing.Item(true, true, true, rad(45), rad(-45), rad(45));
        assertEquals(rad(30), Bearing.torso(sword, rad(30), 0, 0), 1e-6);
        assertEquals(rad(27.8), Bearing.torso(sword, rad(30), rad(-30), 0), rad(0.05));
        assertEquals(0, Bearing.torso(Bearing.Item.NONE, rad(30), 0, 0), 1e-9);
        assertEquals(rad(30), Bearing.shoulder(0, rad(-30), 0), 1e-6);
        assertEquals(rad(-60), Bearing.shoulder(0, rad(60), 0), 1e-6);
        assertEquals(rad(26.1), Bearing.shoulder(rad(30), rad(-30), 0), rad(0.05));
        assertEquals(rad(39.3), Bearing.shoulder(rad(30), rad(-30), rad(-30)), rad(0.05));
    }
}
