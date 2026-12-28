package dev.hytalevr.plugin;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertNotNull;
import static org.junit.jupiter.api.Assertions.assertNull;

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
}
