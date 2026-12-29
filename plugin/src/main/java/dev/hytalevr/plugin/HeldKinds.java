package dev.hytalevr.plugin;

import java.util.Locale;

/**
 * What the VR mod needs to know about a held item, from its id, its
 * PlayerAnimationsId and which components it has. Kept free of Hytale's
 * classes so it can be tested on its own.
 *
 * <p>Kinds: crossbow, bow, gun (pointed and fired), spear (thrown when a
 * held attack is let go), staff (cast by holding), throw (bombs, kunai, darts
 * and throwing arrows), shield, glider, farm (hoes, sickles, shears and
 * watering cans: Hytale's own click does their work), weapon, tool, food,
 * drill (runs while the trigger is held, not swung), spyglass (raised to the eye to
 * look through), block, item or none.
 */
final class HeldKinds {
    private HeldKinds() {}

    static String kindOf(String id, String animations, boolean weapon, boolean tool, boolean consumable,
                         boolean block) {
        final String name = lower(id);
        final String anim = lower(animations);
        // Words like "bow" and "rifle" only mean a weapon on weapons and
        // gadgets: a Rainbow Trout isn't a bow, nor a Moray Eel (held with
        // rifle animations) a gun.
        final boolean armed = weapon || name.startsWith("weapon_") || name.startsWith("tool_");
        if (armed && (anim.contains("crossbow") || name.contains("crossbow"))) return "crossbow";
        if (armed && (isBow(anim) || isBow(name))) return "bow";
        if (armed && (isAimed(anim) || isAimed(name))) return "gun";
        if (name.startsWith("weapon_spear") || anim.equals("spear") && name.contains("spear")) return "spear";
        if (anim.equals("staff") || anim.equals("spellbook") || anim.equals("wand")
                || name.startsWith("weapon_staff") || name.startsWith("weapon_spellbook")
                || name.startsWith("weapon_wand") || name.contains("broomstick")) return "staff";
        if (isThrown(name) || anim.equals("throwing_knife")) return "throw";
        if (name.startsWith("weapon_shield") || anim.equals("shield")) return "shield";
        if (name.startsWith("glider") || anim.equals("glider")) return "glider";
        if (isFarming(name) || isFarming(anim)) return "farm";
        // A drill runs while its trigger is held; a swing would be one plain hit.
        if (name.startsWith("tool_drill") || anim.equals("drill")) return "drill";
        if (name.startsWith("tool_spyglass") || name.contains("spyglass")) return "spyglass";
        // The map is a tool by name only: it's opened, not swung.
        if (name.equals("tool_map")) return "item";
        if (weapon) return "weapon";
        if (tool) return "tool";
        if (consumable) return "food";
        if (block) return "block";
        return "item";
    }

    /**
     * "+hp&lt;health&gt;/&lt;max&gt;", which the mod buzzes the controllers by when it
     * drops. With the max, so putting on armor doesn't look like a hit.
     * Empty when there's no health to tell.
     */
    static String healthFlag(float health, float max) {
        if (!Float.isFinite(health) || !Float.isFinite(max) || max <= 0) return "";
        return String.format(Locale.ROOT, "+hp%.2f/%.2f", Math.max(health, 0f), max);
    }

    /** "+stamina&lt;now&gt;/&lt;max&gt;" for the mod's wrist display, or "" when there's none to tell. */
    static String staminaFlag(float stamina, float max) {
        if (!Float.isFinite(stamina) || !Float.isFinite(max) || max <= 0) return "";
        return String.format(Locale.ROOT, "+stamina%.1f/%.1f", Math.max(stamina, 0f), max);
    }

    /** "+mana&lt;now&gt;/&lt;max&gt;", likewise. */
    static String manaFlag(float mana, float max) {
        if (!Float.isFinite(mana) || !Float.isFinite(max) || max <= 0) return "";
        return String.format(Locale.ROOT, "+mana%.1f/%.1f", Math.max(mana, 0f), max);
    }

    /** "+time&lt;minutes since midnight&gt;" in the world, for the same. */
    static String timeFlag(int hour, int minute) {
        return "+time" + (hour * 60 + minute);
    }

    /**
     * How many shots are left: "+ammo&lt;loaded&gt;/&lt;max&gt;" for a weapon that is
     * loaded first (max above 0), then "+spare&lt;n&gt;" for the arrows carried, or
     * "+spare*" when shooting doesn't use them up. A spare below 0 means the
     * weapon takes none.
     */
    static String ammoFlag(float loaded, float max, int spare, boolean endless) {
        final StringBuilder flag = new StringBuilder();
        if (Float.isFinite(loaded) && Float.isFinite(max) && max >= 1)
            flag.append("+ammo").append(Math.max((int) loaded, 0)).append('/').append((int) max);
        if (spare >= 0) flag.append("+spare").append(endless ? "*" : Integer.toString(spare));
        return flag.toString();
    }

    private static String lower(String text) {
        return text == null ? "" : text.toLowerCase(Locale.ROOT);
    }

    /** Pointed and fired rather than drawn or swung: guns, the hookshot, the flamethrower and the like. */
    static boolean isAimed(String name) {
        for (String word : new String[] {"gun", "pistol", "rifle", "musket", "blunderbuss", "hookshot", "grapple",
                "flintlock", "flamethrower"})
            if (name.contains(word)) return true;
        return false;
    }

    static boolean isBow(String name) {
        return name.contains("bow") && !name.contains("bowl");
    }

    /** Thrown from the hand: bombs, grenades, kunai, darts and throwing arrows. */
    static boolean isThrown(String name) {
        for (String prefix : new String[] {"weapon_bomb", "weapon_grenade", "weapon_kunai", "weapon_dart",
                "weapon_arrow"})
            if (name.startsWith(prefix)) return true;
        return false;
    }

    /**
     * Whether an item that launches something when used is thrown by hand, not
     * shot, cast or set up. Rubble, eggs and barrels are blocks or plain items.
     */
    static boolean throwsByHand(String id, String kind) {
        final String name = lower(id);
        if (name.startsWith("tool_") || name.startsWith("rune_") || name.startsWith("weapon_deployable")) return false;
        return switch (kind) {
            case "spear", "throw", "item", "block", "food" -> true;
            default -> false;
        };
    }

    static boolean isFarming(String name) {
        for (String word : new String[] {"hoe", "sickle", "shears", "watering", "feedbag", "fertilizer"})
            if (name.equals(word) || name.startsWith("tool_" + word) || name.equals(word + "_can"))
                return true;
        return name.startsWith("farming_collar");
    }
}
