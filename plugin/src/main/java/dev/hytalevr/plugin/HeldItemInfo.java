package dev.hytalevr.plugin;

import java.util.LinkedHashSet;
import java.util.Map;
import java.util.Set;
import java.util.TreeMap;
import java.util.function.Function;

/**
 * What the VR mod needs to draw a held item itself, and its one-line JSON
 * form for the ITEM message. Fields left null are left out. Kept free of
 * Hytale's classes so it can be tested on its own.
 */
final class HeldItemInfo {
    /** One of the holding player's animations: first and third person files, either may be null. */
    record Anim(String firstPerson, String thirdPerson, float speed, boolean loop) {}

    String id;
    String kind;
    String model;
    String texture;
    float scale = 1;
    String animation;
    String set;
    /** Face textures in the order front, back, left, right, top, bottom. */
    String[] cube;
    /** 0xRRGGBB, or null when the block isn't tinted. */
    Integer tint;
    /** Hytale draws one in each hand, like daggers. */
    boolean dual;
    final Map<String, Anim> anims = new TreeMap<>();
    /** The mod author's .hytalevr.json, already reserialized as a JSON object on one line. */
    String vr;

    /** Every file the JSON mentions, in the order they appear. */
    Set<String> paths() {
        final Set<String> paths = new LinkedHashSet<>();
        paths.add(model);
        paths.add(texture);
        paths.add(animation);
        if (cube != null) for (String face : cube) paths.add(face);
        for (Anim anim : anims.values()) {
            paths.add(anim.firstPerson());
            paths.add(anim.thirdPerson());
        }
        paths.remove(null);
        return paths;
    }

    /** The JSON on one line; hashOf gives a file's hash, or null for one the server doesn't have. */
    String toJson(Function<String, String> hashOf) {
        final StringBuilder out = new StringBuilder(1024).append('{');
        field(out, "id", id);
        field(out, "kind", kind);
        field(out, "model", model);
        field(out, "texture", texture);
        name(out, "scale").append(number(scale));
        field(out, "animation", animation);
        field(out, "set", set);
        if (dual) name(out, "dual").append(true);
        if (cube != null) {
            name(out, "cube").append('[');
            for (int i = 0; i < cube.length; i++) {
                if (i > 0) out.append(',');
                // An empty path rather than a null keeps the array's type simple to read.
                quote(out, cube[i] == null ? "" : cube[i]);
            }
            out.append(']');
        }
        if (tint != null)
            name(out, "tint").append('[').append(tint >> 16 & 255).append(',').append(tint >> 8 & 255)
                    .append(',').append(tint & 255).append(']');
        if (!anims.isEmpty()) {
            name(out, "anims").append('{');
            for (Map.Entry<String, Anim> entry : anims.entrySet()) {
                final Anim anim = entry.getValue();
                name(out, entry.getKey()).append('{');
                field(out, "fp", anim.firstPerson());
                field(out, "tp", anim.thirdPerson());
                name(out, "speed").append(number(anim.speed()));
                name(out, "loop").append(anim.loop());
                out.append('}');
            }
            out.append('}');
        }
        name(out, "hashes").append('{');
        for (String path : paths()) field(out, path, hashOf.apply(path));
        out.append('}');
        if (vr != null) name(out, "vr").append(vr);
        return out.append('}').toString();
    }

    private static void field(StringBuilder out, String name, String value) {
        if (value != null) quote(name(out, name), value);
    }

    /** Starts a member of the object being written, with a comma unless it's the first. */
    private static StringBuilder name(StringBuilder out, String name) {
        if (out.charAt(out.length() - 1) != '{') out.append(',');
        quote(out, name);
        return out.append(':');
    }

    /** JSON has no NaN or infinity. */
    static String number(float value) {
        return Float.isFinite(value) ? Float.toString(value) : "0";
    }

    static void quote(StringBuilder out, String text) {
        out.append('"');
        for (int i = 0; i < text.length(); i++) {
            final char c = text.charAt(i);
            if (c == '"' || c == '\\') out.append('\\').append(c);
            else if (c < 0x20 || c == 0x7f || Character.isSurrogate(c))
                // Control characters would break the line, a lone surrogate the UTF-8.
                out.append(String.format("\\u%04x", (int) c));
            else out.append(c);
        }
        out.append('"');
    }
}
