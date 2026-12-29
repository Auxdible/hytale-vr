package dev.hytalevr.plugin;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertNull;
import static org.junit.jupiter.api.Assertions.assertTrue;

import com.hypixel.hytale.protocol.packets.entities.PlayAnimation;
import com.hypixel.hytale.protocol.packets.interface_.CustomPageEvent;
import com.hypixel.hytale.protocol.packets.interface_.CustomPageEventType;
import java.lang.foreign.Arena;
import java.lang.foreign.MemorySegment;
import java.lang.foreign.ValueLayout;
import java.nio.charset.StandardCharsets;
import java.util.List;
import org.junit.jupiter.api.Test;

class GameLinkTest {
    private static CustomPageEvent event(String data) {
        return new CustomPageEvent(CustomPageEventType.Data, data);
    }

    @Test
    void takesOnlyItsOwn() {
        assertEquals(List.of("HELLO hytale-vr 1", "BOW own"), GameLink.lines(event("HytaleVR>HELLO hytale-vr 1\nBOW own\n")));
        assertEquals(List.of("A"), GameLink.lines(event("HytaleVR>" + "x".repeat(5000) + "\nA\n")), "too long a line");
        assertNull(GameLink.lines(event("{\"Button\":\"HytaleVR>\"}")));
        assertNull(GameLink.lines(event(null)));
        assertNull(GameLink.lines(GameLink.packet("AIM none none")));
    }

    /** The mod writes these packets by hand, as LINK tells it. */
    @Test
    void tellsHowToWriteOne() {
        final String text = "HytaleVR>A\n";
        try (Arena arena = Arena.ofConfined()) {
            final CustomPageEvent packet = event(text);
            final MemorySegment bytes = arena.allocate(packet.computeSize());
            packet.serialize(bytes, 0);
            final byte[] start = {1, 1, (byte) text.length()};
            for (int i = 0; i < start.length; i++) assertEquals(start[i], bytes.get(ValueLayout.JAVA_BYTE, i));
            assertEquals(start.length + text.length(), packet.computeSize());
        }
        assertEquals("LINK " + CustomPageEvent.PACKET_ID + " 0101", GameLink.invitation());
        assertFalse(CustomPageEvent.IS_COMPRESSED, "the mod doesn't compress");
        assertFalse(PlayAnimation.IS_COMPRESSED, "nor read compressed ones");
    }

    /** The mod looks for the mark near the packet's start, with the line right behind it. */
    @Test
    void putsTheLineBehindTheMark() {
        try (Arena arena = Arena.ofConfined()) {
            final PlayAnimation packet = GameLink.packet("é".repeat(100));
            final MemorySegment bytes = arena.allocate(packet.computeSize());
            packet.serialize(bytes, 0);
            final String all = new String(bytes.toArray(ValueLayout.JAVA_BYTE), StandardCharsets.ISO_8859_1);
            final int mark = all.indexOf(GameLink.MARK);
            assertTrue(mark > 0 && mark + GameLink.MARK.length() < 64);
            assertEquals("\u00c8\u0001", all.substring(mark + 9, mark + 11), "200 bytes");
            assertEquals(packet.computeSize(), mark + 11 + 200);
        }
        assertTrue(GameLink.MOST * 3 < 4_096_000);
    }
}
