package dev.hytalevr.plugin;

/**
 * A step of crafting by hand at the anvil: "look" asks where the anvil is,
 * "open" begins with the held bar or shows the metals the anvil works, "lay" puts the held bar on it, "pick" chooses the metal or weapon numbered
 * {@code choice} (-1 for none), "back" goes a step back, "upgrade" makes
 * the anvil itself better, "blow" strikes it, and "stop" gives up.
 */
public record CraftMessage(int id, Step step, int choice, double[] look) {
    public enum Step { LOOK, OPEN, LAY, PICK, BACK, UPGRADE, BLOW, STOP }

    /** Parses "CRAFT id step choice lx ly lz", with the client's look; returns null for anything else. */
    public static CraftMessage parse(String line) {
        final String[] parts = line.trim().split("\\s+");
        if (parts.length != 7 || !parts[0].equals("CRAFT")) return null;
        final Step step = switch (parts[2]) {
            case "look" -> Step.LOOK;
            case "open" -> Step.OPEN;
            case "lay" -> Step.LAY;
            case "pick" -> Step.PICK;
            case "back" -> Step.BACK;
            case "upgrade" -> Step.UPGRADE;
            case "blow" -> Step.BLOW;
            case "stop" -> Step.STOP;
            default -> null;
        };
        final double[] id = Numbers.parse(parts, 1, 1), v = Numbers.parse(parts, 3, 4);
        if (step == null || id == null || v == null || id[0] != (int) id[0] || v[0] != (int) v[0]) return null;
        final double[] look = RayMath.normalize(v[1], v[2], v[3]);
        return look == null ? null : new CraftMessage((int) id[0], step, (int) v[0], look);
    }
}
