package dev.hytalevr.plugin;

import java.util.Set;
import java.util.concurrent.ConcurrentHashMap;

/**
 * Which of Hytale's chest windows one player goes through by hand. The server
 * opens them as it always does, with their lid, sound, reach and rules, but the
 * player's game never hears of it, so its flat screen stays shut and the mod
 * shows what's inside. Kept free of Hytale's classes so it can be tested on its
 * own. The packets and the world's thread both ask it things.
 */
final class ChestWatch {
    /** How long the mod's wish to do this lasts, and how soon after a chest is used its window comes, in nanoseconds. */
    static final long WANTED = 3_000_000_000L, COMES = 1_000_000_000L;
    static final int NONE = -1;

    private final Set<Integer> kept = ConcurrentHashMap.newKeySet();
    private volatile boolean wanted, coming;
    private volatile long wantedAt, usedAt;
    private volatile int open = NONE;

    /** The mod shows chests by hand, as it says again every second. */
    void want(long now) {
        wantedAt = now;
        wanted = true;
    }

    /** The player uses a chest. */
    void used(long now) {
        if (!wanted || now - wantedAt > WANTED) return;
        usedAt = now;
        coming = true;
    }

    private boolean isComing(long now) {
        return coming && now - usedAt <= COMES;
    }

    /** Whether the page that goes with a chest is kept from the player's game. */
    boolean keepsPage(long now) {
        return isComing(now);
    }

    /** Whether the chest's window that just opened is. */
    boolean keepsOpened(int window, long now) {
        if (!isComing(now)) return false;
        coming = false;
        kept.add(window);
        open = window;
        return true;
    }

    boolean keepsChange(int window) {
        return kept.contains(window);
    }

    boolean keepsClosed(int window) {
        if (!kept.remove(window)) return false;
        if (open == window) open = NONE;
        return true;
    }

    /** The window of the chest the player has open by hand, or NONE. */
    int open() {
        return open;
    }

    /** All that are open, to shut them. */
    int[] all() {
        return kept.stream().mapToInt(Integer::intValue).toArray();
    }
}
