package dev.hytalevr.plugin;

import java.util.Base64;
import java.util.List;
import java.util.Locale;
import java.util.function.Consumer;

/**
 * The rules behind the ITEM and FILE messages: which look an item has, which
 * animations are sent and which files may be read. Kept free of Hytale's
 * classes so it can be tested on its own.
 */
final class ItemRules {
    /** The largest file handed over, in bytes. */
    static final int MAX_FILE = 8 * 1024 * 1024;
    /** File bytes in one FILE line; divisible by 3, so every line is whole base64 without padding but the last. */
    static final int CHUNK = 24000;
    /** The largest .hytalevr.json that's read, in bytes. */
    static final int MAX_VR_FILE = 8 * 1024;
    static final String MODEL = ".blockymodel";
    static final String VR_FILE = ".hytalevr.json";
    /** Hytale's plains grass, for a block that only says "the biome's color". */
    static final int GRASS = 0x8DBF4B;

    private ItemRules() {}

    /** A look an item takes on while a player stat is in a range (Hytale's ItemAppearanceCondition). */
    record Look(int stat, boolean gliding, boolean percent, float min, float max, String model, String texture) {}

    /** Reads a player stat for a look: its value, or 0..100 when percent. NaN when the player hasn't got it. */
    interface Stats {
        float value(Look look);
    }

    /**
     * The first look whose stat is in range (both ends included), or null for
     * the item's own. Hytale picks on the client, out of our sight: that the
     * first match wins is assumed. No item of Hytale's has two that change the
     * model at once, so the order only matters for mods.
     */
    static Look pick(List<Look> looks, Stats stats) {
        for (Look look : looks) {
            final float value = stats.value(look);
            if (value >= look.min() && value <= look.max()) return look;  // never true for NaN
        }
        return null;
    }

    /** Animations worth sending: holding still, and those that go with a held trigger. */
    static boolean isSentAnimation(String name) {
        if (name == null) return false;
        if (name.equals("Idle") || name.equals("Drill") || name.equals("Water")) return true;
        for (String word : new String[] {"Charging", "Charged", "Shoot", "Consume", "Cast", "Guard", "Throw", "Soak",
                "Reload"})
            if (name.contains(word)) return true;
        return false;
    }

    /**
     * The color a block is shown in, 0xRRGGBB, or null for none: its own tint,
     * else grass green by as much as it takes on the biome's color (0..100).
     */
    static Integer tint(int own, int biomePercent) {
        if ((own & 0xffffff) != 0xffffff) return own & 0xffffff;
        if (biomePercent <= 0) return null;
        final int percent = Math.min(biomePercent, 100);
        int mixed = 0;
        for (int shift = 16; shift >= 0; shift -= 8)
            mixed |= (255 * (100 - percent) + (GRASS >> shift & 255) * percent) / 100 << shift;
        return mixed;
    }

    /** Where a mod author's VR settings for a model are, or null when it isn't a model. */
    static String vrFile(String model) {
        return model != null && model.endsWith(MODEL)
                ? model.substring(0, model.length() - MODEL.length()) + VR_FILE : null;
    }

    /**
     * Whether a client may ask for this file. Files are only ever looked up by
     * name among Hytale's loaded assets, never on disk; this also keeps odd
     * names and other kinds of file out.
     */
    static boolean isServedPath(String path) {
        if (path.isEmpty() || path.length() > 512 || path.startsWith("/") || path.contains("..")) return false;
        for (int i = 0; i < path.length(); i++) {
            final char c = path.charAt(i);
            if (c < 0x20 || c == 0x7f || c == '\\' || c == ':') return false;
        }
        final String name = path.toLowerCase(Locale.ROOT);
        return name.endsWith(MODEL) || name.endsWith(".blockyanim") || name.endsWith(".png")
                || name.endsWith(VR_FILE);
    }

    /** The answer for a file that isn't there, isn't served or is too big. */
    static String noFile(String path) {
        return "FILE 0 -1 - " + path;
    }

    /** The FILE lines that carry a file, in order. An empty file is one line with "-" for its bytes. */
    static void fileLines(String path, byte[] bytes, Consumer<String> send) {
        if (bytes.length == 0) {
            send.accept("FILE 0 0 - " + path);
            return;
        }
        for (int offset = 0; offset < bytes.length; offset += CHUNK) {
            final int end = Math.min(offset + CHUNK, bytes.length);
            send.accept("FILE " + offset + " " + bytes.length + " "
                    + Base64.getEncoder().encodeToString(java.util.Arrays.copyOfRange(bytes, offset, end))
                    + " " + path);
        }
    }
}
