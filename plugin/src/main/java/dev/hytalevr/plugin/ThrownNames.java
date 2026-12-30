package dev.hytalevr.plugin;

import java.util.function.Predicate;

/** Which item something flying is, from its projectile's or its model's name. */
final class ThrownNames {
    private ThrownNames() {}

    /** The item's id, or null for what can't be caught (arrows, bullets, spells). */
    static String itemOf(String projectile, Predicate<String> exists) {
        if (projectile == null || projectile.isEmpty()) return null;
        String name = projectile.startsWith("Projectile_Config_") ? projectile.substring(18) : projectile;
        if (name.endsWith("_Goblin")) name = name.substring(0, name.length() - 7);
        if (name.contains("Arrow") || name.contains("Bullet")) return null;
        for (String id : new String[] {"Weapon_" + name, name, "Throwable_" + name}) if (exists.test(id)) return id;
        // What mobs throw has names of its own.
        final boolean trork = name.contains("Trork");
        String like = null;
        if (name.contains("Goo_Bomb")) return null;
        if (name.contains("Alchemist_Bomb")) like = "Weapon_Bomb_Potion_Poison";
        else if (name.contains("Bomb")) like = "Weapon_Bomb";
        else if (name.endsWith("Spear")) like = trork ? "Weapon_Spear_Stone_Trork" : "Weapon_Spear_Tribal";
        else if (name.endsWith("Axe")) like = trork ? "Weapon_Axe_Stone_Trork" : "Weapon_Axe_Tribal";
        else if (name.contains("Dagger")) like = "Weapon_Dart_Tribal";
        else if (name.contains("Rubble")) like = "Rubble_Stone";
        return like != null && exists.test(like) ? like : null;
    }
}
