package dev.hytalevr.plugin;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertNotNull;
import static org.junit.jupiter.api.Assertions.assertNull;

import java.util.List;
import org.junit.jupiter.api.Test;

class PackMessageTest {
    @Test
    void readsEachStep() {
        assertEquals(PackMessage.Step.OPEN, PackMessage.parse("PACK 1 open").step());
        assertEquals(PackMessage.Step.LOOK, PackMessage.parse("PACK 2 look").step());
        assertEquals(PackMessage.Step.SHUT, PackMessage.parse("PACK 3 shut").step());
        assertEquals(new PackMessage(4, PackMessage.Step.MOVE, -2, 35, 12, -1, 0, 7),
                PackMessage.parse("PACK 4 move -2 35 12 -1 0 7"));
        assertEquals(new PackMessage(5, PackMessage.Step.DROP, -9, 3, 1, 0, 0, 2), PackMessage.parse("PACK 5 drop -9 3 1 2"));
    }

    @Test
    void refusesWhatIsNotInThePack() {
        assertNull(PackMessage.parse("PACK 4 move -2 35 12 -1 0"));
        assertNull(PackMessage.parse("PACK 4 move -2 35 0 -1 0 7"), "nothing of it");
        assertNull(PackMessage.parse("PACK 4 move 0 35 1 -1 0 7"), "a chest's window");
        assertNull(PackMessage.parse("PACK 4 move -2 35 1 -12 0 7"), "the rune bag");
        assertNull(PackMessage.parse("PACK 4 move -2 -1 1 -1 0 7"));
        assertNull(PackMessage.parse("PACK 4 drop -2 1 1 0"));
        assertNull(PackMessage.parse("PACK x open"));
        assertNull(PackMessage.parse("PACK 4 eat"));
        assertNotNull(PackMessage.parse("PACK 4 drop -3 1 1 1"));
    }

    @Test
    void readsChestsAndSearches() {
        assertEquals(PackMessage.Step.CHESTS, PackMessage.parse("PACK 1 chests").step());
        assertEquals(new PackMessage(4, PackMessage.Step.MOVE, 1, 53, 12, -2, 0, 7),
                PackMessage.parse("PACK 4 move 1 53 12 -2 0 7"));
        assertEquals("oak log", PackMessage.search("PACK 5 find Oak Log"));
        assertEquals("", PackMessage.search("PACK 5 find "));
        assertNull(PackMessage.search("PACK 5 look"));
        assertEquals(true, PackMessage.finds("lo oak", "Dark Oak Log"));
        assertEquals(true, PackMessage.finds("", "Dark Oak Log"));
        assertEquals(false, PackMessage.finds("oak bed", "Dark Oak Log"));
    }

    @Test
    void writesSlots() {
        assertEquals("PACK slot -2 4 3 64 100 -1 Oak Log", PackMessage.slotLine(-2, 4, 3, 64, 100, -1, "Oak Log"));
        assertEquals("PACK slot -1 0 0", PackMessage.slotLine(-1, 0, 0, 0, 0, 0, ""));
    }

    @Test
    void namesFitTheLetters() {
        assertEquals("Epee en fer", PackMessage.plainName("Épée en fer"));
        assertEquals("", PackMessage.plainName("Железный меч"));
        assertEquals(28, PackMessage.plainName("A very long name for one small stick").length());
    }

    @Test
    void wearShowsOnlyOnceThereIsSome() {
        assertEquals(-1, PackMessage.wear(0, 0));
        assertEquals(-1, PackMessage.wear(80, 80));
        assertEquals(50, PackMessage.wear(40, 80));
        assertEquals(1, PackMessage.wear(0.1, 80));
        assertEquals(0, PackMessage.wear(0, 80));
    }

    @Test
    void readsThePagesAndButtons() {
        assertEquals(new PackMessage(6, PackMessage.Step.PAGE, 3, 12, 2, 0, 0, 0), PackMessage.parse("PACK 6 page 3 12 2"));
        assertEquals(new PackMessage(7, PackMessage.Step.MAKE, 0, 29, 0, 0, 0, 4), PackMessage.parse("PACK 7 make 29 0 4"));
        assertEquals(new PackMessage(8, PackMessage.Step.DO, 0, 4, 0, 0, 0, 0), PackMessage.parse("PACK 8 do 4"));
        assertEquals(new PackMessage(9, PackMessage.Step.QUICK, -3, 1, 1, 0, 0, 5), PackMessage.parse("PACK 9 quick -3 1 5"));
        assertNull(PackMessage.parse("PACK 9 quick 2 1 5"), "a chest's window");
        assertNull(PackMessage.parse("PACK 7 make 29 1000 4"));
        assertNull(PackMessage.parse("PACK 6 page 3 -1 0"));
    }

    @Test
    void sendsOnlyWhatChanged() {
        final List<String> before = List.of("PACK shelf 1 0 1 0 1 1", "PACK tab 0 Tools", "PACK thing 0 1 1 0 Torch");
        final List<String> now = List.of("PACK shelf 1 0 1 0 1 1", "PACK tab 0 Tools", "PACK thing 0 1 1 1 Torch");
        assertEquals(List.of(), PackMessage.changes(before, before));
        assertEquals(List.of("PACK thing 0 1 1 1 Torch"), PackMessage.changes(before, now));
        assertEquals(4, PackMessage.changes(List.of(), now).size());
        final List<String> bag = List.of("PACK shelf 0 0 0 0 1 0");
        assertEquals(List.of("PACK shelf 0 0 0 0 1 0", "PACK shown"), PackMessage.changes(now, bag));
    }

    @Test
    void textsLoseTheirMarkup() {
        assertEquals("Liked by Boars. Don't -", PackMessage.plainText("Liked by <color is=\"#fff\">Boars</color>.\\n Don\u2019t \u2022{count}"));
        assertEquals("Health +9", PackMessage.amount("Health", 9, false));
        assertEquals("Fall resistance -2.5%", PackMessage.amount("Fall resistance", -2.5f, true));
        assertEquals("", PackMessage.amount("Mana", 0, false));
    }
}
