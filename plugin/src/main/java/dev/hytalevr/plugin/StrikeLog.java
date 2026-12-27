package dev.hytalevr.plugin;

/**
 * Which strikes the mod was already told about. Hytale's client sends each one
 * several times while it lasts. Free of Hytale's classes so it can be tested.
 */
final class StrikeLog {
    private static final int KEPT = 16;
    private final long[] keys = new long[KEPT];
    private final boolean[] hits = new boolean[KEPT];
    private int count;

    /** The line to send for this strike, or null when it says nothing new. */
    synchronized String see(int chain, int operation, boolean stab, boolean hit) {
        final long key = (long) chain << 32 | operation & 0xffffffffL;
        for (int i = Math.max(0, count - KEPT); i < count; ++i) {
            final int at = i % KEPT;
            if (keys[at] != key) continue;
            if (!hit || hits[at]) return null;
            hits[at] = true;
            return line(stab, true);
        }
        keys[count % KEPT] = key;
        hits[count % KEPT] = hit;
        ++count;
        if (count == 2 * KEPT) count = KEPT;  // the same places, without ever running over
        return line(stab, hit);
    }

    private static String line(boolean stab, boolean hit) {
        return "STRIKE " + (stab ? "stab" : "cut") + (hit ? " hit" : "");
    }
}
