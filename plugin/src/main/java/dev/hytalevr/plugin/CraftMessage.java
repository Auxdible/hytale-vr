package dev.hytalevr.plugin;

/**
 * A step of crafting by hand at a bench. "look" asks where the bench is, "open"
 * begins with the held metal, or shows what the bench works with, "lay" puts what
 * you hold on it, "pick" chooses what's numbered {@code choice} (-1 for none),
 * "back" goes a step back, "amount" changes how many are made at once, "upgrade"
 * makes the bench itself better, "blow" is one stroke of the work and "again"
 * goes on after something's done. At a furnace and the like, "put" and "take"
 * move the stack keyed {@code choice} in and out, and "light" lights it or puts it
 * out. "stop" gives up.
 */
public record CraftMessage(int id, Step step, int choice, double[] look) {
    public enum Step { LOOK, OPEN, LAY, PICK, BACK, AMOUNT, UPGRADE, BLOW, AGAIN, PUT, TAKE, LIGHT, STOP }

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
            case "amount" -> Step.AMOUNT;
            case "upgrade" -> Step.UPGRADE;
            case "blow" -> Step.BLOW;
            case "again" -> Step.AGAIN;
            case "put" -> Step.PUT;
            case "take" -> Step.TAKE;
            case "light" -> Step.LIGHT;
            case "stop" -> Step.STOP;
            default -> null;
        };
        final double[] id = Numbers.parse(parts, 1, 1), v = Numbers.parse(parts, 3, 4);
        if (step == null || id == null || v == null || id[0] != (int) id[0] || v[0] != (int) v[0]) return null;
        final double[] look = RayMath.normalize(v[1], v[2], v[3]);
        return look == null ? null : new CraftMessage((int) id[0], step, (int) v[0], look);
    }
}
