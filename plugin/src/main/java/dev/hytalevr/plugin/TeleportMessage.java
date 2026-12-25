package dev.hytalevr.plugin;

/**
 * The VR mod's teleport requests: "ARC id ..." asks where the hand's arc
 * lands and "JUMP id ..." goes there. The rest is a ray as in AimMessage.
 */
public record TeleportMessage(int id, boolean jump, AimMessage ray) {

    /** Returns null for anything else. */
    public static TeleportMessage parse(String line) {
        final String[] parts = line.trim().split("\\s+", 3);
        if (parts.length != 3 || !(parts[0].equals("ARC") || parts[0].equals("JUMP"))) return null;
        final AimMessage ray = AimMessage.parse("AIM " + parts[2]);
        if (ray == null) return null;
        try {
            return new TeleportMessage(Integer.parseInt(parts[1]), parts[0].equals("JUMP"), ray);
        } catch (NumberFormatException e) {
            return null;
        }
    }

    /** "ARC id result" or "JUMP id result", as the VR mod reads it. */
    public String reply(String result) {
        return (jump ? "JUMP " : "ARC ") + id + " " + result;
    }
}
