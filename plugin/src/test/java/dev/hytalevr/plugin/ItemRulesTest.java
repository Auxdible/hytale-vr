package dev.hytalevr.plugin;

import static org.junit.jupiter.api.Assertions.assertArrayEquals;
import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertNull;
import static org.junit.jupiter.api.Assertions.assertSame;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.io.ByteArrayOutputStream;
import java.util.ArrayList;
import java.util.Base64;
import java.util.List;
import org.junit.jupiter.api.Test;

class ItemRulesTest {
    @Test
    void picksTheFirstLookInRange() {
        final ItemRules.Look low = new ItemRules.Look(3, false, false, 0, 20, "rusty", null);
        final ItemRules.Look mid = new ItemRules.Look(3, false, false, 20, 40, "worn", null);
        final List<ItemRules.Look> looks = List.of(low, mid);
        assertSame(low, ItemRules.pick(looks, look -> 0));
        assertSame(low, ItemRules.pick(looks, look -> 20));
        assertSame(mid, ItemRules.pick(looks, look -> 40));
        assertNull(ItemRules.pick(looks, look -> 41));
        assertNull(ItemRules.pick(looks, look -> Float.NaN));
        assertNull(ItemRules.pick(List.of(), look -> 0));
    }

    @Test
    void sendsOnlyHoldingAnimations() {
        for (String name : new String[] {"Idle", "Drill", "Water", "ShootCharging", "GuardBash", "ThrowSpear", "Reload"})
            assertTrue(ItemRules.isSentAnimation(name), name);
        for (String name : new String[] {"Run", "IdleLong", "SwingLeft", "WaterIdle", "Crouch"})
            assertFalse(ItemRules.isSentAnimation(name), name);
        assertFalse(ItemRules.isSentAnimation(null));
    }

    @Test
    void tintsByOwnColorThenBiome() {
        assertNull(ItemRules.tint(-1, 0));
        assertNull(ItemRules.tint(0xffffff, 0));
        assertEquals(0x67b62d, ItemRules.tint(0xff67b62d, 100));
        assertEquals(ItemRules.GRASS, ItemRules.tint(-1, 100));
        assertEquals(0xc6dfa5, ItemRules.tint(-1, 50));
    }

    @Test
    void findsTheVrFile() {
        assertEquals("Items/Bow/Iron.hytalevr.json", ItemRules.vrFile("Items/Bow/Iron.blockymodel"));
        assertNull(ItemRules.vrFile("Items/Bow/Iron.png"));
        assertNull(ItemRules.vrFile(null));
    }

    @Test
    void servesOnlyModelFiles() {
        for (String path : new String[] {"Items/A b.blockymodel", "x.blockyanim", "BlockTextures/G.png",
                "Items/A.hytalevr.json"})
            assertTrue(ItemRules.isServedPath(path), path);
        for (String path : new String[] {"", "Items/A.json", "../a.png", "Items/../../a.png", "/etc/a.png",
                "C:/a.png", "Items\\a.png", "a.png\0", "Sounds/a.ogg", "png"})
            assertFalse(ItemRules.isServedPath(path), path);
    }

    @Test
    void splitsFilesIntoLines() {
        final byte[] bytes = new byte[ItemRules.CHUNK * 2 + 5];
        for (int i = 0; i < bytes.length; i++) bytes[i] = (byte) (i * 31);
        final List<String> lines = new ArrayList<>();
        ItemRules.fileLines("a b.png", bytes, lines::add);
        assertEquals(3, lines.size());
        final ByteArrayOutputStream joined = new ByteArrayOutputStream();
        for (String line : lines) {
            final String[] parts = line.split(" ", 5);
            assertEquals("FILE", parts[0]);
            assertEquals(joined.size(), Integer.parseInt(parts[1]));
            assertEquals(bytes.length, Integer.parseInt(parts[2]));
            joined.writeBytes(Base64.getDecoder().decode(parts[3]));
            assertEquals("a b.png", parts[4]);
        }
        assertArrayEquals(bytes, joined.toByteArray());
    }

    @Test
    void answersForEmptyAndMissingFiles() {
        final List<String> lines = new ArrayList<>();
        ItemRules.fileLines("a.png", new byte[0], lines::add);
        assertEquals(List.of("FILE 0 0 - a.png"), lines);
        assertEquals("FILE 0 -1 - b.png", ItemRules.noFile("b.png"));
    }
}
