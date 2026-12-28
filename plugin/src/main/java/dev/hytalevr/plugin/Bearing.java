package dev.hytalevr.plugin;

/**
 * How a VR player's body stands under the headset, for the other players.
 * Angles are Hytale's, in radians: yaw 0 looks along -Z and grows to the left,
 * pitch grows upward, and roll grows as the head tilts to the left.
 */
final class Bearing {
    /** How far a standing player's head turns before the body comes along. */
    private static final double NECK = Math.toRadians(35);
    /** A body that stands turns after the head this slowly, one that walks this fast, seconds. */
    private static final double STANDING = 2.5, WALKING = 0.15;
    /** More than anyone tilts their head. */
    private static final double MOST_TILT = Math.toRadians(60);

    /** Which way a head looks and how it tilts. */
    record Head(double yaw, double pitch, double roll) {}

    /**
     * What Hytale's games turn along with the look while an item is held: the
     * torso (Belly) with its yaw, the shoulders with its pitch, and how far
     * the head goes before the whole body does.
     */
    record Item(boolean torso, boolean rightShoulder, boolean leftShoulder, double mostYaw, double down, double up) {
        static final Item NONE = new Item(false, false, false, NECK, -Math.PI / 2, Math.PI / 2);
    }

    private double yaw = Double.NaN;

    /** The head with this way ahead and this way out of its top (unit directions in the world). */
    static Head head(double[] ahead, double[] top) {
        final double level = Math.hypot(ahead[0], ahead[2]);
        // Straight up or down, only the top of the head says where it faces.
        final double steady = Math.clamp((level - 0.15) / 0.25, 0, 1);
        final double by = -ahead[1] * (1 - steady);
        final double x = ahead[0] + by * top[0], z = ahead[2] + by * top[2];
        final double[] right = RayMath.normalize(-ahead[2], 0, ahead[0]);
        double roll = 0;
        if (right != null) {
            final double[] up = {right[1] * ahead[2] - right[2] * ahead[1], right[2] * ahead[0] - right[0] * ahead[2],
                    right[0] * ahead[1] - right[1] * ahead[0]};
            roll = Math.atan2(-ArmPoses.dot(top, right), ArmPoses.dot(top, up)) * steady;
        }
        return new Head(Math.atan2(-x, -z), Math.asin(Math.clamp(ahead[1], -1, 1)),
                Math.clamp(roll, -MOST_TILT, MOST_TILT));
    }

    /** The level way that a yaw faces. */
    static double[] way(double yaw) {
        return new double[] {-Math.sin(yaw), 0, -Math.cos(yaw)};
    }

    /**
     * Turns the body for the next {@code seconds}. Standing, it stays until
     * the head turns far. Walking, it goes {@code aside} of the head, as
     * Hytale turns it for a step sideways.
     */
    double turn(double head, double aside, boolean walking, double most, double seconds) {
        if (Double.isNaN(yaw)) yaw = head;
        final double to = walking ? head + aside : head;
        yaw += wrap(to - yaw) * (1 - Math.exp(-seconds / (walking ? WALKING : STANDING)));
        // Past this, the other games would turn the body themselves.
        final double limit = walking ? most : Math.min(most, NECK);
        yaw = wrap(head + Math.clamp(wrap(yaw - head), -limit, limit));
        return yaw;
    }

    /** Takes the body's turn from Hytale, as when climbing or sitting. */
    double follow(double hytales) {
        return yaw = hytales;
    }

    /** How far the held item turns the torso to the left of the body. */
    static double torso(Item item, double yaw, double pitch, double roll) {
        if (!item.torso()) return 0;
        final double[] ahead = ArmPoses.rotate(look(yaw, pitch, roll), new double[] {0, 0, -1});
        return 2 * Math.atan2(-ahead[0], 1 - ahead[2]);
    }

    /** How far the held item turns the shoulders about the model's x axis, for a look from the body. */
    static double shoulder(double yaw, double pitch, double roll) {
        final double[] top = ArmPoses.rotate(look(yaw, pitch, roll), new double[] {0, 1, 0});
        return 2 * Math.atan2(top[2], 1 + top[1]);
    }

    /** The turn Hytale's games give the head in the model, which faces +z. */
    private static double[] look(double yaw, double pitch, double roll) {
        final double[] y = {0, Math.sin(yaw / 2), 0, Math.cos(yaw / 2)};
        return ArmPoses.multiply(ArmPoses.multiply(y, about(-pitch)),
                new double[] {0, 0, Math.sin(-roll / 2), Math.cos(-roll / 2)});
    }

    /** A turn about the model's x axis. */
    static double[] about(double angle) {
        return new double[] {Math.sin(angle / 2), 0, 0, Math.cos(angle / 2)};
    }

    static double wrap(double angle) {
        return Math.atan2(Math.sin(angle), Math.cos(angle));
    }
}
