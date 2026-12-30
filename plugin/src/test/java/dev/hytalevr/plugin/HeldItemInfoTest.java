package dev.hytalevr.plugin;

import static org.junit.jupiter.api.Assertions.assertEquals;

import java.util.List;
import org.junit.jupiter.api.Test;

class HeldItemInfoTest {
    @Test
    void writesOnlyWhatThereIs() {
        final HeldItemInfo info = new HeldItemInfo();
        info.id = "Food_Bread";
        info.kind = "food";
        assertEquals("{\"id\":\"Food_Bread\",\"kind\":\"food\",\"scale\":1.0,\"hashes\":{}}", info.toJson(path -> "x"));
    }

    @Test
    void writesEverything() {
        final HeldItemInfo info = new HeldItemInfo();
        info.id = "B";
        info.kind = "block";
        info.model = "m.blockymodel";
        info.texture = "t.png";
        info.scale = 0.5f;
        info.animation = "a.blockyanim";
        info.set = "Block";
        info.dual = true;
        info.cube = new String[] {"s.png", "s.png", "s.png", "s.png", "u.png", null};
        info.tint = 0x67b62d;
        info.anims.put("Idle", new HeldItemInfo.Anim("i.blockyanim", null, 0.5f, true));
        info.vr = "{\"grip\":[0,1,0]}";
        assertEquals("{\"id\":\"B\",\"kind\":\"block\",\"model\":\"m.blockymodel\",\"texture\":\"t.png\",\"scale\":0.5,"
                        + "\"animation\":\"a.blockyanim\",\"set\":\"Block\",\"dual\":true,"
                        + "\"cube\":[\"s.png\",\"s.png\",\"s.png\",\"s.png\",\"u.png\",\"\"],\"tint\":[103,182,45],"
                        + "\"anims\":{\"Idle\":{\"fp\":\"i.blockyanim\",\"speed\":0.5,\"loop\":true}},"
                        // The server doesn't have u.png.
                        + "\"hashes\":{\"m.blockymodel\":\"h\",\"t.png\":\"h\",\"a.blockyanim\":\"h\",\"s.png\":\"h\","
                        + "\"i.blockyanim\":\"h\"},\"vr\":{\"grip\":[0,1,0]}}",
                info.toJson(path -> path.equals("u.png") ? null : "h"));
    }

    @Test
    void listsEachFileOnce() {
        final HeldItemInfo info = new HeldItemInfo();
        info.model = "m";
        info.texture = "t";
        info.cube = new String[] {"t", "t", "t", "t", "u", "d"};
        info.anims.put("Idle", new HeldItemInfo.Anim(null, "i", 1, true));
        assertEquals(List.of("m", "t", "u", "d", "i"), List.copyOf(info.paths()));
    }

    @Test
    void escapesText() {
        final StringBuilder out = new StringBuilder();
        HeldItemInfo.quote(out, "a\"b\\c\nd\u00e9\ud800");
        assertEquals("\"a\\\"b\\\\c\\u000ad\u00e9\\ud800\"", out.toString());
        assertEquals("0", HeldItemInfo.number(Float.NaN));
    }
}
