package dev.hytalevr.plugin;

/**
 * What the player does with their backpack in VR: "open" shows it, "look" asks
 * what changed, "shut" puts it away, "move" takes {@code count} of what's in one
 * slot to another, and "drop" throws them out. Slots are Hytale's: a section
 * (-1 the hotbar, -2 the bag, -3 armor, -5 the off hand's, -9 the backpack
 * upgrade) and a number in it. {@code key} is the number the plugin gave the
 * item that's expected there. Kept free of Hytale's classes so it can be tested
 * on its own.
 */
public record PackMessage(int id, Step step, int section, int slot, int count, int toSection, int toSlot, int key) {
    public enum Step { OPEN, LOOK, SHUT, MOVE, DROP }

    static final int HOTBAR = -1, STORAGE = -2, ARMOR = -3, UTILITY = -5, BACKPACK = -9;
    /** The sections that are shown, in the order they're sent. */
    static final int[] SECTIONS = {HOTBAR, STORAGE, BACKPACK, UTILITY, ARMOR};

    /**
     * Parses "PACK id open|look|shut", "PACK id move section slot count section slot key" and
     * "PACK id drop section slot count key"; returns null for anything else.
     */
    public static PackMessage parse(String line) {
        final String[] parts = line.trim().split("\\s+");
        if (parts.length < 3 || !parts[0].equals("PACK")) return null;
        final int[] v = new int[parts.length];
        try {
            for (int i = 1; i < parts.length; i++) if (i != 2) v[i] = Integer.parseInt(parts[i]);
        } catch (NumberFormatException e) {
            return null;
        }
        final PackMessage message = switch (parts[2]) {
            case "open" -> parts.length == 3 ? new PackMessage(v[1], Step.OPEN, 0, 0, 0, 0, 0, 0) : null;
            case "look" -> parts.length == 3 ? new PackMessage(v[1], Step.LOOK, 0, 0, 0, 0, 0, 0) : null;
            case "shut" -> parts.length == 3 ? new PackMessage(v[1], Step.SHUT, 0, 0, 0, 0, 0, 0) : null;
            case "move" -> parts.length == 9 ? new PackMessage(v[1], Step.MOVE, v[3], v[4], v[5], v[6], v[7], v[8]) : null;
            case "drop" -> parts.length == 7 ? new PackMessage(v[1], Step.DROP, v[3], v[4], v[5], 0, 0, v[6]) : null;
            default -> null;
        };
        if (message == null || message.step.ordinal() < Step.MOVE.ordinal()) return message;
        final boolean to = message.step == Step.DROP || isShown(message.toSection) && message.toSlot >= 0;
        return isShown(message.section) && message.slot >= 0 && message.count > 0 && message.key > 0 && to ? message : null;
    }

    static boolean isShown(int section) {
        for (int shown : SECTIONS) if (shown == section) return true;
        return false;
    }

    /** What the mod's blocky letters can write of a name, or "" for one in another script. */
    static String plainName(String name) {
        final String text = java.text.Normalizer.normalize(name, java.text.Normalizer.Form.NFD)
                .replaceAll("\\p{M}", "").replaceAll("\\p{Cntrl}", " ").trim();
        for (int i = 0; i < text.length(); i++) if (text.charAt(i) > 0x7e) return "";
        return text.length() > 28 ? text.substring(0, 28).trim() : text;
    }

    /** "PACK slot section slot key count most wear name", or without the rest for an empty one. */
    static String slotLine(int section, int slot, int key, int count, int most, int wear, String name) {
        final String place = "PACK slot " + section + " " + slot + " ";
        return key == 0 ? place + "0" : place + key + " " + count + " " + most + " " + wear + " " + name;
    }

    /** How whole something is, 0 to 100, or -1 for what doesn't wear or hasn't yet. */
    static int wear(double left, double most) {
        if (!(most > 0) || !(left < most)) return -1;
        return (int) Math.max(0, Math.min(99, Math.ceil(100 * left / most)));
    }
}
