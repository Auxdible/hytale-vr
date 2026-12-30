package dev.hytalevr.plugin;

/**
 * What the player does with their backpack in VR: "open" shows it, "look" asks
 * what changed, "shut" puts it away, "move" takes {@code count} of what's in one
 * slot to another, and "drop" throws them out. "quick" sends a slot's stack
 * where Hytale's shift and click would. "page" turns the pack to another page:
 * the bag, crafting, memories or Creative's items, a tab there and a page of
 * it; "make" takes what's shown there, and "do" is one of the bag's buttons
 * (sort it, sort the upgrade, quick stack, put all, take all, and the last four for a chest).
 * "chests" says again and again that the player goes through chests by hand. Slots are Hytale's: a section
 * (-1 the hotbar, -2 the bag, -3 armor, -5 the off hand's, -9 the backpack
 * upgrade; 1 is the chest that's open) and a number in it. {@code key} is the number the plugin gave the
 * item that's expected there. Kept free of Hytale's classes so it can be tested
 * on its own.
 */
public record PackMessage(int id, Step step, int section, int slot, int count, int toSection, int toSlot, int key) {
    public enum Step { OPEN, LOOK, SHUT, MOVE, DROP, QUICK, PAGE, MAKE, DO, CHESTS }

    static final int HOTBAR = -1, STORAGE = -2, ARMOR = -3, UTILITY = -5, BACKPACK = -9, CHEST = 1;
    /** The sections that are shown, in the order they're sent. */
    static final int[] SECTIONS = {HOTBAR, STORAGE, BACKPACK, UTILITY, ARMOR};

    /**
     * Parses "PACK id open|look|shut|chests", "PACK id move section slot count section slot key" and
     * "PACK id drop section slot count key", "PACK id quick section slot key", "PACK id page which tab page",
     * "PACK id make place count key" (count 0: a whole stack) and "PACK id do button"; returns null for anything
     * else. For a page, which is in section, the tab in slot and the page in count; for the bag's buttons, the
     * button is in slot.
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
            case "chests" -> parts.length == 3 ? new PackMessage(v[1], Step.CHESTS, 0, 0, 0, 0, 0, 0) : null;
            case "shut" -> parts.length == 3 ? new PackMessage(v[1], Step.SHUT, 0, 0, 0, 0, 0, 0) : null;
            case "move" -> parts.length == 9 ? new PackMessage(v[1], Step.MOVE, v[3], v[4], v[5], v[6], v[7], v[8]) : null;
            case "drop" -> parts.length == 7 ? new PackMessage(v[1], Step.DROP, v[3], v[4], v[5], 0, 0, v[6]) : null;
            case "quick" -> parts.length == 6 ? new PackMessage(v[1], Step.QUICK, v[3], v[4], 1, 0, 0, v[5]) : null;
            case "page" -> parts.length == 6 && v[3] >= 0 && v[4] >= 0 && v[5] >= 0
                    ? new PackMessage(v[1], Step.PAGE, v[3], v[4], v[5], 0, 0, 0) : null;
            case "make" -> parts.length == 6 && v[3] >= 0 && v[4] >= 0 && v[4] <= 100 && v[5] > 0
                    ? new PackMessage(v[1], Step.MAKE, 0, v[3], v[4], 0, 0, v[5]) : null;
            case "do" -> parts.length == 4 && v[3] >= 0 ? new PackMessage(v[1], Step.DO, 0, v[3], 0, 0, 0, 0) : null;
            default -> null;
        };
        if (message == null || message.step.ordinal() < Step.MOVE.ordinal()
                || message.step.ordinal() > Step.QUICK.ordinal()) return message;
        final boolean to = message.step != Step.MOVE || isShown(message.toSection) && message.toSlot >= 0;
        return isShown(message.section) && message.slot >= 0 && message.count > 0 && message.key > 0 && to ? message : null;
    }

    static boolean isShown(int section) {
        for (int shown : SECTIONS) if (shown == section) return true;
        return section == CHEST;
    }

    /** What "PACK id find words" looks for, in small letters; "" for no more of that, null for another message. */
    static String search(String line) {
        final String[] parts = line.trim().split("\\s+", 4);
        if (parts.length < 3 || !parts[0].equals("PACK") || !parts[2].equals("find")) return null;
        return parts.length == 4 ? parts[3].toLowerCase(java.util.Locale.ROOT) : "";
    }

    /** Whether a name has every word that's looked for, or the start of it, in any order. */
    static boolean finds(String search, String name) {
        final String in = name.toLowerCase(java.util.Locale.ROOT);
        for (String word : search.trim().split("\\s+")) if (!in.contains(word)) return false;
        return true;
    }

    /** What the mod's blocky letters can write of a name, or "" for one in another script. */
    static String plainName(String name) {
        return plain(name, 28);
    }

    static String plain(String name, int most) {
        final String text = java.text.Normalizer.normalize(name, java.text.Normalizer.Form.NFD)
                .replaceAll("\\p{M}", "").replaceAll("\\p{Cntrl}", " ").trim();
        for (int i = 0; i < text.length(); i++) if (text.charAt(i) > 0x7e) return "";
        return text.length() > most ? text.substring(0, most).trim() : text;
    }

    /** Hytale's longer texts without their colors, blanks to fill in and line breaks, as far as the letters can write them. */
    static String plainText(String text) {
        return plain(text.replaceAll("<[^>]*>", "").replaceAll("\\{[^}]*}", "").replace("\\n", " ")
                .replace('\u2019', '\'').replace('\u2018', '\'').replace('\u201c', '"').replace('\u201d', '"')
                .replace('\u2013', '-').replace('\u2014', '-').replace('\u2022', '-').replace("\u2026", "...")
                .replaceAll("\\s+", " "), 240);
    }

    /**
     * What to send of a page so the mod has it as it is now: only the lines that changed, or all of it, begun by its
     * first line and ended by "PACK shown", when there's more or less on it than before.
     */
    static java.util.List<String> changes(java.util.List<String> before, java.util.List<String> now) {
        if (before.equals(now)) return java.util.List.of();
        final java.util.List<String> out = new java.util.ArrayList<>();
        if (before.size() != now.size() || !before.get(0).equals(now.get(0))) {
            out.addAll(now);
            out.add("PACK shown");
            return out;
        }
        for (int i = 0; i < now.size(); i++) if (!now.get(i).equals(before.get(i))) out.add(now.get(i));
        return out;
    }

    /** "PACK slot section slot key count most wear name", or without the rest for an empty one. */
    static String slotLine(int section, int slot, int key, int count, int most, int wear, String name) {
        final String place = "PACK slot " + section + " " + slot + " ";
        return key == 0 ? place + "0" : place + key + " " + count + " " + most + " " + wear + " " + name;
    }

    /** "Health +9", "Physical resistance +6%"; "" for none. */
    static String amount(String of, float amount, boolean percent) {
        final long tenths = Math.round(amount * 10.0);
        if (tenths == 0) return "";
        final String number = tenths % 10 == 0 ? Long.toString(Math.abs(tenths) / 10)
                : Math.abs(tenths) / 10 + "." + Math.abs(tenths) % 10;
        return of.replace('_', ' ') + (tenths > 0 ? " +" : " -") + number + (percent ? "%" : "");
    }

    /** How whole something is, 0 to 100, or -1 for what doesn't wear or hasn't yet. */
    static int wear(double left, double most) {
        if (!(most > 0) || !(left < most)) return -1;
        return (int) Math.max(0, Math.min(99, Math.ceil(100 * left / most)));
    }
}
