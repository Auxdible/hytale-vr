package dev.hytalevr.plugin;

import static org.junit.jupiter.api.Assertions.assertEquals;

import org.junit.jupiter.api.Test;

class HeldKindsTest {
    private static String kind(String id, String animations, boolean weapon, boolean tool) {
        return HeldKinds.kindOf(id, animations, weapon, tool, false, false);
    }

    @Test
    void healthFlag() {
        assertEquals("+hp85.50/100.00", HeldKinds.healthFlag(85.5f, 100f));
        assertEquals("+hp0.00/100.00", HeldKinds.healthFlag(-3f, 100f));
        assertEquals("", HeldKinds.healthFlag(5f, 0f));
        assertEquals("", HeldKinds.healthFlag(Float.NaN, 100f));
        assertEquals("+stamina7.5/10.0", HeldKinds.staminaFlag(7.5f, 10f));
        assertEquals("", HeldKinds.staminaFlag(7.5f, 0f));
        assertEquals("+mana42.0/100.0", HeldKinds.manaFlag(42f, 100f));
        assertEquals("", HeldKinds.manaFlag(0f, 0f));
        assertEquals("+time870", HeldKinds.timeFlag(14, 30));
    }

    @Test
    void ammoFlag() {
        assertEquals("+ammo5/6+spare24", HeldKinds.ammoFlag(5f, 6f, 24, false));
        assertEquals("+ammo0/6+spare*", HeldKinds.ammoFlag(0f, 6f, 0, true));
        assertEquals("+spare24", HeldKinds.ammoFlag(0f, 0f, 24, false));
        assertEquals("", HeldKinds.ammoFlag(0f, 0f, -1, true));
        assertEquals("", HeldKinds.ammoFlag(Float.NaN, 6f, -1, false));
    }

    @Test
    void rangedWeapons() {
        assertEquals("bow", kind("Weapon_Shortbow_Vampire", "Bow", true, false));
        assertEquals("crossbow", kind("Weapon_Crossbow_Iron", "Crossbow", true, false));
        assertEquals("gun", kind("Weapon_Handgun", "Handgun", true, false));
        assertEquals("gun", kind("Weapon_Flamethrower_Scrap_Dungeon", "Goblin_Flamethrower", true, false));
        assertEquals("gun", kind("Tool_Hookshot", "Hookshot", false, false));
        assertEquals("gun", kind("Weapon_Blowgun_Tribal", "Sword", true, false));
    }

    @Test
    void fishAreNotWeapons() {
        assertEquals("food", HeldKinds.kindOf("Fish_Trout_Rainbow_Item", "Item", false, false, true, false));
        assertEquals("item", kind("Fish_Eel_Moray_Item", "Rifle", false, false));
    }

    @Test
    void heldMoves() {
        assertEquals("spear", kind("Weapon_Spear_Tribal", "Spear", true, false));
        assertEquals("weapon", kind("Weapon_Battleaxe_Scythe_Void", "Spear", true, false));
        assertEquals("staff", kind("Weapon_Staff_Wood_Rotten", "Staff", true, false));
        assertEquals("staff", kind("Weapon_Spellbook_Rekindle_Embers", "Spellbook", true, false));
        assertEquals("staff", kind("Weapon_Wand_Wood_Rotten", "Wand", true, false));
        assertEquals("staff", kind("Halloween_Broomstick", "Staff", true, false));
        assertEquals("throw", kind("Weapon_Bomb_Stun", "Item", false, false));
        assertEquals("throw", kind("Weapon_Kunai", "Throwing_Knife", false, false));
        assertEquals("throw", kind("Weapon_Arrow_Trueshot", "Dagger", true, false));
        assertEquals("weapon", kind("Weapon_Sword_Wood", "Sword", true, false));
    }

    @Test
    void gearAndTools() {
        assertEquals("shield", kind("Weapon_Shield_Wood", "Shield", true, false));
        assertEquals("glider", kind("Glider_Scrap", "Glider", false, false));
        assertEquals("farm", kind("Tool_Hoe_Thorium", "Hoe", false, false));
        assertEquals("farm", kind("Tool_Sickle_Steel_Rusty", "Sickle", false, false));
        assertEquals("farm", kind("Tool_Shears_Basic", "Shears", false, false));
        assertEquals("farm", kind("Tool_Watering_Can", "Watering_Can", false, false));
        assertEquals("farm", kind("Tool_Feedbag", "Block", false, true));
        assertEquals("farm", kind("Tool_Fertilizer_Crystal", "Block", false, true));
        assertEquals("farm", kind("Farming_Collar", "Item", false, true));
        assertEquals("drill", kind("Tool_Drill_Scrap", "Drill", false, true));
        assertEquals("item", kind("Tool_Map", "Block", false, true));
        assertEquals("spyglass", kind("Tool_Spyglass", "Item", false, false));
        assertEquals("tool", kind("Tool_Pickaxe_Wood", "Pickaxe", false, true));
        assertEquals("tool", kind("Tool_Shovel_Thorium", "Shovel", false, true));
    }
}
