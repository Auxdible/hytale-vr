package dev.hytalevr.plugin;

import java.util.List;

/**
 * What's in the utility slots, as the VR mod reads it: "OFFHAND active shows
 * name|name|..." with nothing for an empty slot. "OFFHAND slot" from the mod
 * asks for that one, or -1 for none. Kept free of Hytale's classes so it can
 * be tested on its own.
 */
final class OffHandLine {
    /** Not a slot. */
    static final int INVALID = Integer.MIN_VALUE;

    private OffHandLine() {}

    static String format(int active, boolean shows, List<String> names) {
        final StringBuilder out = new StringBuilder("OFFHAND ").append(active).append(shows ? " 1 " : " 0 ");
        for (int i = 0; i < names.size(); i++) {
            if (i > 0) out.append('|');
            out.append(plain(names.get(i)));
        }
        return out.toString();
    }

    /** The slot asked for, or INVALID. */
    static int parse(String line) {
        try {
            final int slot = Integer.parseInt(line.substring("OFFHAND ".length()).trim());
            return slot >= -1 ? slot : INVALID;
        } catch (NumberFormatException | IndexOutOfBoundsException e) {
            return INVALID;
        }
    }

    /** "Weapon_Shield_Iron" as "Shield Iron", for an item without a name in the player's language. */
    static String nameFromId(String id) {
        final String name = id.substring(id.lastIndexOf(':') + 1);
        final int first = name.indexOf('_');
        return (first > 0 && first < name.length() - 1 ? name.substring(first + 1) : name).replace('_', ' ');
    }

    private static String plain(String name) {
        final String text = name.replaceAll("[|\\p{Cntrl}]", " ").trim();
        return text.length() > 40 ? text.substring(0, 40) : text;
    }
}
