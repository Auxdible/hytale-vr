package dev.hytalevr.plugin;

/**
 * Remembers how the client's axes map to the server's. One pair of looks can't
 * always tell: looking straight down, or straight along an axis, several
 * mappings fit equally well, and people look straight down just when they lean
 * over an edge. The mapping never changes while playing, so the last clear
 * answer is better than a guess.
 */
public final class AxisMemory {
    /** How far from both horizontal axes' zero a look must be to tell the flips apart. */
    private static final double MIN_SIDE = 0.3;
    /** How many looks in a row must agree: during a quick turn the server's look lags and can fit a wrong flip. */
    private static final int AGREE = 3;
    /** The same for giving up a known mapping. A guest's look can lag for as long as a snap turn takes to arrive. */
    private static final int AGREE_AGAIN = 60;

    private AxisMapping known;
    private AxisMapping candidate;
    private int agreed;

    /** Learns from a pair of looks. Returns the mapping, or null while it isn't known. */
    public synchronized AxisMapping note(double[] clientLook, double[] serverLook) {
        if (!tells(clientLook) || !tells(serverLook)) return known;
        final AxisMapping found = AxisMapping.find(clientLook, serverLook);
        if (found == null) return known;
        agreed = found == candidate ? agreed + 1 : 1;
        candidate = found;
        if (agreed >= (known == null ? AGREE : AGREE_AGAIN)) known = found;
        return known;
    }

    private static boolean tells(double[] look) {
        return Math.abs(look[0]) > MIN_SIDE && Math.abs(look[2]) > MIN_SIDE;
    }
}
