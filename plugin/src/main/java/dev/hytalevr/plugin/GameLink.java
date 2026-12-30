package dev.hytalevr.plugin;

import com.hypixel.hytale.logger.HytaleLogger;
import com.hypixel.hytale.protocol.AnimationSlot;
import com.hypixel.hytale.protocol.Packet;
import com.hypixel.hytale.protocol.packets.entities.PlayAnimation;
import com.hypixel.hytale.protocol.packets.interface_.CustomPageEvent;
import com.hypixel.hytale.server.core.universe.PlayerRef;
import java.util.List;
import java.util.Map;
import java.util.UUID;
import java.util.concurrent.ConcurrentHashMap;
import java.util.function.BiConsumer;
import java.util.logging.Level;

/**
 * The link to the mods of players who joined from another PC. They can't reach
 * {@link BridgeServer}, so its lines travel inside Hytale's own connection.
 *
 * <p>To a player they go as an animation for a creature that isn't there,
 * which Hytale's game ignores, so it doesn't matter who has the mod. The mod
 * reads along and answers with a page event marked the same way, which is
 * taken out here before Hytale's server sees it. It only does so after LINK,
 * so a server without this plugin never gets one.
 */
final class GameLink {
    /** What tells our packets apart. The mod looks for the same. */
    static final String MARK = "HytaleVR>";
    /** No creature has a number below 0. */
    private static final int NOBODY = -47823;
    /** Longer lines than any the mod sends. */
    private static final int MAX_LINE = 4096, MAX_LINES = 256;
    /** Hytale takes text up to 4,096,000 bytes, and a letter here is three at most. */
    static final int MOST = 1_300_000;

    private boolean failed;
    private final BiConsumer<BridgeServer.Client, String> onLine;
    private final Map<UUID, BridgeServer.Client> clients = new ConcurrentHashMap<>();

    GameLink(BiConsumer<BridgeServer.Client, String> onLine) {
        this.onLine = onLine;
    }

    /** Tells a player's mod, if they have it, that it can talk to us and with which packet. */
    static void invite(PlayerRef player) {
        send(player, invitation());
    }

    /** "LINK", the packet's number, and its bytes before the text. */
    static String invitation() {
        return "LINK " + CustomPageEvent.PACKET_ID + " 0101";
    }

    private static void send(PlayerRef player, String line) {
        // One that's too long would fail on Hytale's network thread and throw the player out.
        if (line.length() > MOST) return;
        player.getPacketHandler().writeNoCache(packet(line));
    }

    static PlayAnimation packet(String line) {
        return new PlayAnimation(NOBODY, MARK, line, AnimationSlot.Status);
    }

    /** The lines in a packet from a mod, or null when it's Hytale's own. */
    static List<String> lines(Packet packet) {
        if (!(packet instanceof CustomPageEvent event) || event.data == null || !event.data.startsWith(MARK)) return null;
        return event.data.substring(MARK.length()).lines().limit(MAX_LINES)
                .filter(line -> !line.isEmpty() && line.length() <= MAX_LINE).toList();
    }

    /** Sees each packet before Hytale's server does. Returns true for ours, which go no further. */
    boolean incoming(PlayerRef player, Packet packet) {
        final List<String> lines = lines(packet);
        if (lines == null) return false;
        for (String line : lines) {
            // A mod starts anew with HELLO, knowing nothing it was told before.
            if (line.startsWith("HELLO ")) clients.remove(player.getUuid());
            try {
                onLine.accept(clients.computeIfAbsent(player.getUuid(),
                        id -> new BridgeServer.Client(player, answer -> send(player, answer))), line);
            } catch (RuntimeException | LinkageError e) {
                // This is Hytale's network thread: a fault would throw the player out.
                if (!failed) HytaleLogger.forEnclosingClass().at(Level.WARNING).withCause(e).log("A line from a VR player's mod failed");
                failed = true;
            }
        }
        return true;
    }

    /** The player is gone. */
    void leave(PlayerRef player) {
        final BridgeServer.Client client = clients.get(player.getUuid());
        // They may be back already, as another one.
        if (client == null || client.player != player) return;
        clients.remove(player.getUuid(), client);
        client.closeQuietly();
    }
}
