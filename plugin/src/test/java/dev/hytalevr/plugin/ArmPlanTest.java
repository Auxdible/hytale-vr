package dev.hytalevr.plugin;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.util.Random;
import org.junit.jupiter.api.Test;

/** Plays an arm as a game does, blending from pose to pose. */
class ArmPlanTest {
    private static final int FRAMES = 60, SECONDS = 30;

    /** What the others see of a moving hand: how far off it is (units), how much its speed is off (share), changes a second. */
    record Seen(double off, double uneven, double changes) {}

    /** A hand going around in front of the body, this many times as fast. */
    private static double[] hand(double time, double fast) {
        final double w = 2 * Math.PI * fast * time;
        return ArmPoses.fromShoulder(new double[] {-0.3 + 0.2 * Math.sin(w * 0.31) + 0.06 * Math.sin(w * 0.83 + 1),
                -0.4 + 0.2 * Math.sin(w * 0.37 + 2) + 0.06 * Math.sin(w * 0.71 + 3), 0.24 + 0.11 * Math.sin(w * 0.29 + 4)});
    }

    private static double[] minus(double[] a, double[] b) {
        return ArmPoses.add(a, ArmPoses.scale(b, -1));
    }

    static Seen play(double fast, double tremble) {
        final Random random = new Random(3);
        final ArmPlan plan = new ArmPlan();
        double off = 0, uneven = 0, speed = 0;
        int changes = 0, pose = -1, count = 0;
        double[] before = null;
        for (int frame = 0; frame < FRAMES * SECONDS; frame++) {
            final double time = (double) frame / FRAMES;
            if (frame % 2 == 0) {
                final double[] shake = new double[3];
                for (int i = 0; i < 3; i++) shake[i] = random.nextGaussian() * tremble;
                plan.follow(ArmPoses.add(hand(time, fast), shake), time);
                if (plan.pose() != pose) changes++;
                pose = plan.pose();
            }
            final double[] shown = plan.palm(time);
            if (frame > FRAMES) {
                // The arm trails by a tenth of a second.
                final double[] real = hand(time - 0.1, fast), was = hand(time - 0.1 - 1.0 / FRAMES, fast);
                final double[] apart = minus(shown, real), went = minus(real, was);
                final double[] jump = minus(minus(shown, before), went);
                off += ArmPoses.dot(apart, apart);
                uneven += ArmPoses.dot(jump, jump);
                speed += ArmPoses.dot(went, went);
                count++;
            }
            before = shown;
        }
        return new Seen(Math.sqrt(off / count), Math.sqrt(uneven / speed), (double) changes / SECONDS);
    }

    @Test
    void movesEvenlyWithTheHand() {
        for (double fast : new double[] {0.3, 1, 2.5}) {
            final Seen seen = play(fast, 0);
            assertTrue(seen.off() < 4, fast + ": " + seen);
            assertTrue(seen.uneven() < 1.2, fast + ": " + seen);
        }
    }

    @Test
    void aStillHandRestsInOnePose() {
        final Seen seen = play(0, 0.1);
        assertTrue(seen.changes() * SECONDS <= 3, seen.toString());
        assertTrue(seen.off() < 6, seen.toString());
    }

    @Test
    void aNewHandStartsWhereItIs() {
        final ArmPlan plan = new ArmPlan();
        assertEquals(-1, plan.pose());
        plan.follow(hand(0, 1), 5);
        assertEquals(ArmPoses.nearestArm(hand(0, 1)), plan.pose());
        plan.stop();
        assertEquals(-1, plan.pose());
    }
}
