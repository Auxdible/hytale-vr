package dev.hytalevr.plugin;

/** How often one kind of item can be thrown: so many in a row, each coming back after a while. */
final class ThrowPace {
    private double left = Double.NaN;
    private double at;

    /** Takes a throw if one is ready. {@code now} in seconds. */
    boolean take(double now, int inARow, double secondsEach) {
        left = Double.isNaN(left) || secondsEach <= 0 ? inARow : Math.min(inARow, left + (now - at) / secondsEach);
        at = now;
        if (left < 0.999) return false;
        left -= 1;
        return true;
    }

    /**
     * Takes a swing. Two arms and a trigger make 9 a second at most, and some may
     * come at once after a lag. Only a changed mod sends more.
     */
    boolean takeSwing(double now) {
        return take(now, 10, 0.1);
    }

    /** Gives back a throw that didn't happen. */
    void giveBack() {
        left += 1;
    }
}
