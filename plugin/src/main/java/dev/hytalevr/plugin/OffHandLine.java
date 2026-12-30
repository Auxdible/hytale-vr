package dev.hytalevr.plugin;

import java.util.ArrayList;
import java.util.List;

/**
 * What's in the utility slots, as the VR mod reads it: "OFFHAND active shows
 * name|name|..." with nothing for an empty slot, and in the hotbar: "HOTBAR
 * active kind name|kind name|..." (see HeldKinds), and "STACKS count wear|..." for both. "OFFHAND slot" from the mod
 * asks for that one, or -1 for none. Kept free of Hytale's classes so it can
 * be tested on its own.
 */
final class OffHandLine {
    /** Not a slot. */
    static final int INVALID = Integer.MIN_VALUE;

    private OffHandLine() {}

    static String format(int active, boolean shows, List<String> names) {
        return list(new StringBuilder("OFFHAND ").append(active).append(shows ? " 1 " : " 0 "), names);
    }

    /** kinds: "" for an empty slot, whose name isn't used. */
    static String hotbar(int active, List<String> kinds, List<String> names) {
        final List<String> items = new ArrayList<>();
        for (int i = 0; i < kinds.size(); i++)
            items.add(kinds.get(i).isEmpty() ? "" : kinds.get(i) + " " + names.get(i));
        return list(new StringBuilder("HOTBAR ").append(active).append(' '), items);
    }

    /** How many are in each slot and how worn (see PackMessage.wear), the off hand's last; count 0 for an empty one. */
    static String stacks(int[] counts, int[] wear) {
        final StringBuilder out = new StringBuilder("STACKS ");
        for (int i = 0; i < counts.length; i++) {
            if (i > 0) out.append('|');
            if (counts[i] > 0) out.append(counts[i]).append(' ').append(wear[i]);
        }
        return out.toString();
    }

    private static String list(StringBuilder out, List<String> names) {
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
