package dev.hytalevr.plugin;

/** Reads the numbers of the mod's lines. */
final class Numbers {
    private Numbers() {}

    /** {@code count} finite numbers from {@code parts[from]} on, or null. */
    static double[] parse(String[] parts, int from, int count) {
        if (parts.length < from + count) return null;
        final double[] values = new double[count];
        try {
            for (int i = 0; i < count; i++) {
                values[i] = Double.parseDouble(parts[from + i]);
                if (!Double.isFinite(values[i])) return null;
            }
        } catch (NumberFormatException e) {
            return null;
        }
        return values;
    }

    /** Whether none is further than this from 0. */
    static boolean within(double[] values, double most) {
        for (double value : values) if (Math.abs(value) > most) return false;
        return true;
    }
}
