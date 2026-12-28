package dev.hytalevr.plugin;

import static org.junit.jupiter.api.Assertions.assertEquals;

import java.util.List;
import org.junit.jupiter.api.Test;

class OffHandLineTest {
    @Test
    void listsTheSlots() {
        assertEquals("OFFHAND 1 1 Iron Shield|Torch||",
                OffHandLine.format(1, true, List.of("Iron Shield", "Torch", "", "")));
        assertEquals("OFFHAND -1 0 a b", OffHandLine.format(-1, false, List.of("a|b\n")));
    }

    @Test
    void listsTheHotbar() {
        assertEquals("HOTBAR 0 weapon Iron Sword||tool Iron Pickaxe",
                OffHandLine.hotbar(0, List.of("weapon", "", "tool"), List.of("Iron Sword", "", "Iron Pickaxe")));
    }

    @Test
    void countsWhatsInTheSlots() {
        assertEquals("STACKS 12 -1||1 80", OffHandLine.stacks(new int[] {12, 0, 1}, new int[] {-1, 0, 80}));
    }

    @Test
    void readsTheSlotAskedFor() {
        assertEquals(2, OffHandLine.parse("OFFHAND 2"));
        assertEquals(-1, OffHandLine.parse("OFFHAND -1"));
        assertEquals(OffHandLine.INVALID, OffHandLine.parse("OFFHAND -2"));
        assertEquals(OffHandLine.INVALID, OffHandLine.parse("OFFHAND "));
        assertEquals(OffHandLine.INVALID, OffHandLine.parse("OFFHAND x"));
    }

    @Test
    void namesAnItemByItsIdWhenItHasNoOther() {
        assertEquals("Shield Iron", OffHandLine.nameFromId("Weapon_Shield_Iron"));
        assertEquals("Torch", OffHandLine.nameFromId("Torch"));
    }
}
