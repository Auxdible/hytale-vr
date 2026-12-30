package dev.hytalevr.plugin;

import static org.junit.jupiter.api.Assertions.assertArrayEquals;
import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertNotNull;
import static org.junit.jupiter.api.Assertions.assertNull;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.util.Set;
import org.junit.jupiter.api.Test;

/** Throwing, catching and parrying: their lines and their geometry. */
class FightingTest {
    @Test
    void readsAThrow() {
        final ThrowMessage arm = ThrowMessage.parse("THROW 7 0.3 -0.2 -0.4 0 0 -2 0.6 arm 0 0 -1");
        assertNotNull(arm);
        assertEquals(7, arm.id());
        assertArrayEquals(new double[] {0.3, -0.2, -0.4}, arm.origin(), 1e-9);
        assertArrayEquals(new double[] {0, 0, -1}, arm.direction(), 1e-9);
        assertEquals(0.6, arm.power(), 1e-9);
        assertFalse(arm.pointed());
        assertTrue(ThrowMessage.parse("THROW 8 0 0 0 0 0 -1 1 point 0 0 -1").pointed());
        assertEquals(1.0, ThrowMessage.parse("THROW 8 0 0 0 0 0 -1 9 arm 0 0 -1").power(), 1e-9);
        assertEquals(ThrowMessage.WEAKEST, ThrowMessage.parse("THROW 8 0 0 0 0 0 -1 0 arm 0 0 -1").power(), 1e-9);
    }

    @Test
    void refusesBrokenLines() {
        assertNull(ThrowMessage.parse("THROW 7 0.3 -0.2 -0.4 0 0 -2 0.6 0 0 -1"));
        assertNull(ThrowMessage.parse("THROW 7 0.3 -0.2 -0.4 0 0 0 0.6 arm 0 0 -1"));
        assertNull(ThrowMessage.parse("THROW 7 9 0 0 0 0 -1 0.6 arm 0 0 -1"));
        assertNull(ThrowMessage.parse("THROW 7 NaN 0 0 0 0 -1 0.6 arm 0 0 -1"));
        assertNull(CatchMessage.parse("CATCH 2 0 0 0 0 0 -1"));
        assertNull(GuardMessage.parse("GUARD 1 0 0 0 0 1 0 1 0 1 0 0 0 0"));
    }

    @Test
    void readsACatchAndAGuard() {
        assertEquals(1, CatchMessage.parse("CATCH 1 0.2 0 -0.4 0 0 -1").hand());
        final GuardMessage guard = GuardMessage.parse("GUARD 0 0.1 -0.3 -0.4 0 2 0 1.2 0.05 1 0 0 0 0 -1");
        assertNotNull(guard);
        assertArrayEquals(new double[] {0, 1, 0}, guard.direction(), 1e-9);
        assertEquals(1.2, guard.reach(), 1e-9);
        assertArrayEquals(new double[] {1, 0, 0}, guard.motion(), 1e-9);
    }

    private static final double[] CHEST = {0, 1.2, 0}, MOB = {0, 1.1, -2};

    @Test
    void aBladeInTheWayMeetsTheBlow() {
        final double[] met = ParryMath.meets(CHEST, MOB, new double[] {0.4, 1.0, -0.5}, new double[] {-0.8, 0.6, 0},
                1.2, 0.05, new double[] {-1.5, 0, 0});
        assertNotNull(met);
        assertEquals(-0.5, met[2], 0.05);
    }

    @Test
    void aBladeElsewhereDoesNot() {
        final double[] sideways = {1.5, 0, 0};
        assertNull(ParryMath.meets(CHEST, MOB, new double[] {1.0, 1.0, 0}, new double[] {1, 0, 0}, 1.2, 0.05, sideways),
                "held out to the side");
        assertNull(ParryMath.meets(CHEST, MOB, new double[] {0.3, 1.0, 0.8}, new double[] {0, 0, 1}, 1.2, 0.05, sideways),
                "behind you");
        assertNull(ParryMath.meets(CHEST, new double[] {0, 1.1, 2}, new double[] {0.4, 1.0, -0.5},
                new double[] {-0.8, 0.6, 0}, 1.2, 0.05, sideways), "struck from behind");
        assertNull(ParryMath.meets(CHEST, MOB, new double[] {0.4, 1.0, -0.5}, new double[] {-0.8, 0.6, 0}, 1.2, 0.05,
                new double[] {0, 0, 3}), "pulled back out of the way");
        assertNull(ParryMath.meets(CHEST, MOB, new double[] {0.4, 1.0, -0.5}, new double[] {-0.8, 0.6, 0}, 1.2, 0.05,
                new double[] {0, 0, 0}), "held still");
    }

    @Test
    void findsTheNearestOfTwoSegments() {
        assertArrayEquals(new double[] {0.5, 0.25}, ParryMath.nearest(new double[] {-1, 1, 1}, new double[] {2, 0, 0},
                new double[] {0, 0, 0}, new double[] {0, 0, 4}), 1e-9);
        assertArrayEquals(new double[] {0, 0}, ParryMath.nearest(new double[] {1, 0, -1}, new double[] {1, 0, 0},
                new double[] {0, 0, 0}, new double[] {0, 0, 4}), 1e-9);
    }

    @Test
    void somethingFastIsCaughtAsItPasses() {
        final double[] palm = {0, 1, 0};
        assertEquals(0.2, RayMath.passes(new double[] {0.2, 1, -2}, new double[] {0, 0, 50}, palm, 0.03, 0.06), 1e-9);
        assertEquals(17.0, RayMath.passes(new double[] {0, 1, -20}, new double[] {0, 0, 50}, palm, 0.03, 0.06), 1e-9);
        assertEquals(1.0, RayMath.passes(new double[] {1, 1, 0}, new double[] {0, 0, 0}, palm, 0.03, 0.06), 1e-9);
    }

    @Test
    void knowsWhatFlies() {
        final Set<String> items = Set.of("Weapon_Spear_Iron", "Weapon_Spear_Stone_Trork", "Weapon_Spear_Tribal",
                "Weapon_Bomb", "Weapon_Bomb_Large_Fire", "Weapon_Kunai", "Rubble_Stone", "Throwable_Explosive_Barrel",
                "Weapon_Arrow_Crude", "Weapon_Bomb_Potion_Poison");
        assertEquals("Weapon_Spear_Iron", ThrownNames.itemOf("Spear_Iron", items::contains));
        assertEquals("Weapon_Spear_Stone_Trork", ThrownNames.itemOf("Trork_Sentry_Spear", items::contains));
        assertEquals("Weapon_Spear_Tribal", ThrownNames.itemOf("Feran_Longtooth_Spear", items::contains));
        assertEquals("Weapon_Bomb_Large_Fire", ThrownNames.itemOf("Bomb_Large_Fire_Goblin", items::contains));
        assertEquals("Weapon_Bomb", ThrownNames.itemOf("Bomb_Fire_Goblin", items::contains));
        assertEquals("Weapon_Bomb_Potion_Poison",
                ThrownNames.itemOf("Skeleton_Burnt_Alchemist_Bomb", items::contains));
        assertEquals("Rubble_Stone", ThrownNames.itemOf("NPC_Rubble_Stone", items::contains));
        assertEquals("Throwable_Explosive_Barrel", ThrownNames.itemOf("Explosive_Barrel", items::contains));
        assertNull(ThrownNames.itemOf("Arrow_FullCharge", items::contains));
        assertNull(ThrownNames.itemOf("Fireball", items::contains));
        assertNull(ThrownNames.itemOf("Weapon_Arrow_Crude", items::contains));
    }

    @Test
    void swingsAsFastAsArmsCanAndNoFaster() {
        final ThrowPace swings = new ThrowPace();
        int hits = 0;
        // Both arms and a trigger, as fast as the mod sends them.
        for (int i = 0; i < 90; i++) assertTrue(swings.takeSwing(i / 9.0));
        for (int i = 0; i < 1000; i++) if (swings.takeSwing(20 + i / 1000.0)) hits++;
        assertTrue(hits <= 20, "a thousand in a second");
    }

    @Test
    void throwsComeBackOverTime() {
        final ThrowPace bombs = new ThrowPace();
        assertTrue(bombs.take(10, 1, 1));
        assertFalse(bombs.take(10.5, 1, 1));
        assertTrue(bombs.take(11.1, 1, 1));
        final ThrowPace kunai = new ThrowPace();
        for (int i = 0; i < 4; i++) assertTrue(kunai.take(20, 4, 1));
        assertFalse(kunai.take(20.1, 4, 1));
        kunai.giveBack();
        assertTrue(kunai.take(20.1, 4, 1));
    }

    @Test
    void onlyThrownThingsAreThrown() {
        assertTrue(HeldKinds.throwsByHand("Weapon_Spear_Iron", "spear"));
        assertTrue(HeldKinds.throwsByHand("Rubble_Stone", "block"));
        assertFalse(HeldKinds.throwsByHand("Weapon_Sword_Iron", "weapon"));
        assertFalse(HeldKinds.throwsByHand("Tool_Hookshot", "gun"));
        assertFalse(HeldKinds.throwsByHand("Rune_Fireball", "item"));
    }
}
