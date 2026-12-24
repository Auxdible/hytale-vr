package dev.hytalevr.plugin;

/** Engine-independent teleport arc: where it goes, and whether you may land there. */
public final class ArcMath {
    /** The arc's shape in blocks and seconds; src/core/teleport.h draws the same one. */
    static final double SPEED = 8, GRAVITY = 10;
    /** How far sideways a jump goes from where you stand. */
    static final double REACH = 8;
    /** How far up and down it goes. The extra bit forgives rounding of where you stand. */
    static final double CLIMB = 1.05, DROP = 4.05;
    /** Kept free on each side within the block you land on, so a body fits beside a wall. */
    static final double MARGIN = 0.35;

    private static final double STEP = 0.02;
    private static final double MAX_TIME = 4;

    private ArcMath() {}

    /** What fills a block's space. UNKNOWN (not loaded) stops the arc but is never landed on. */
    public enum Cell { OPEN, FLUID, SOLID, UNKNOWN }

    @FunctionalInterface
    public interface Blocks {
        Cell at(int x, int y, int z);
    }

    /** Where the arc ended: after time seconds, and where your feet go when ok. */
    public record Result(boolean ok, double time, double x, double y, double z) {
        static Result blocked(double time) {
            return new Result(false, time, 0, 0, 0);
        }
    }

    /** A block a line runs into: how far along (0 to 1), and which way it crossed the face (one axis is set). */
    private record Hit(double along, int x, int y, int z, int stepX, int stepY, int stepZ) {}

    /** Traces the arc from the hand along direction (unit length), for a player with these feet and eye. */
    public static Result trace(double[] feet, double[] eye, double[] hand, double[] direction, Blocks blocks) {
        // A hand pushed through a wall can't throw from its other side.
        if (firstSolid(eye, hand, blocks) != null) return Result.blocked(0);
        double[] from = hand;
        for (int i = 1; i * STEP <= MAX_TIME; i++) {
            final double[] to = at(hand, direction, i * STEP);
            final Hit hit = firstSolid(from, to, blocks);
            if (hit != null) return land(feet, hand, direction, (i - 1 + hit.along) * STEP, hit, blocks);
            if (Math.hypot(to[0] - feet[0], to[2] - feet[2]) > REACH || to[1] < feet[1] - DROP) {
                return Result.blocked(i * STEP);
            }
            from = to;
        }
        return Result.blocked(MAX_TIME);
    }

    static double[] at(double[] hand, double[] direction, double t) {
        return new double[] {hand[0] + direction[0] * SPEED * t,
                hand[1] + direction[1] * SPEED * t - 0.5 * GRAVITY * t * t,
                hand[2] + direction[2] * SPEED * t};
    }

    private static Result land(double[] feet, double[] hand, double[] direction, double time, Hit hit, Blocks blocks) {
        final Result blocked = Result.blocked(time);
        if (hit.stepY > 0) return blocked;  // a ceiling
        // Against a block's side you go up onto it, so the way up must be free too.
        if (hit.stepY == 0 && stops(blocks.at(hit.x - hit.stepX, hit.y + 1, hit.z - hit.stepZ))) return blocked;
        if (blocks.at(hit.x, hit.y, hit.z) != Cell.SOLID) return blocked;
        if (blocks.at(hit.x, hit.y + 1, hit.z) != Cell.OPEN || blocks.at(hit.x, hit.y + 2, hit.z) != Cell.OPEN) {
            return blocked;
        }
        final double top = hit.y + 1;
        if (top > feet[1] + CLIMB || top < feet[1] - DROP) return blocked;
        final double[] end = at(hand, direction, time);
        final double x = Math.clamp(end[0], hit.x + MARGIN, hit.x + 1 - MARGIN);
        final double z = Math.clamp(end[2], hit.z + MARGIN, hit.z + 1 - MARGIN);
        if (Math.hypot(x - feet[0], z - feet[2]) > REACH) return blocked;
        return new Result(true, time, x, top, z);
    }

    private static boolean stops(Cell cell) {
        return cell == Cell.SOLID || cell == Cell.UNKNOWN;
    }

    /** Walks the blocks a line passes through, in order, to the first that stops it; null when none does. */
    private static Hit firstSolid(double[] from, double[] to, Blocks blocks) {
        final int[] cell = new int[3];
        final int[] step = new int[3];
        final double[] next = new double[3];   // how far along the next face on each axis is
        final double[] every = new double[3];  // and how far apart its faces are
        for (int axis = 0; axis < 3; axis++) {
            final double way = to[axis] - from[axis];
            cell[axis] = (int) Math.floor(from[axis]);
            step[axis] = way > 0 ? 1 : way < 0 ? -1 : 0;
            next[axis] = step[axis] == 0 ? Double.POSITIVE_INFINITY
                    : (cell[axis] + (step[axis] > 0 ? 1 : 0) - from[axis]) / way;
            every[axis] = step[axis] == 0 ? Double.POSITIVE_INFINITY : Math.abs(1 / way);
        }
        while (true) {
            final int axis = next[0] < next[1] ? (next[0] < next[2] ? 0 : 2) : (next[1] < next[2] ? 1 : 2);
            final double along = next[axis];
            if (along > 1) return null;
            cell[axis] += step[axis];
            next[axis] += every[axis];
            if (stops(blocks.at(cell[0], cell[1], cell[2]))) {
                return new Hit(along, cell[0], cell[1], cell[2],
                        axis == 0 ? step[0] : 0, axis == 1 ? step[1] : 0, axis == 2 ? step[2] : 0);
            }
        }
    }
}
