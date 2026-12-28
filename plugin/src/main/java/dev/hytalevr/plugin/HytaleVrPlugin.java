package dev.hytalevr.plugin;

import com.hypixel.hytale.protocol.Packet;
import com.hypixel.hytale.protocol.packets.interaction.SyncInteractionChains;
import com.hypixel.hytale.server.core.io.adapter.PacketAdapters;
import com.hypixel.hytale.server.core.io.adapter.PacketFilter;
import com.hypixel.hytale.server.core.io.adapter.PlayerPacketWatcher;
import com.hypixel.hytale.server.core.modules.singleplayer.SingleplayerModule;
import com.hypixel.hytale.server.core.plugin.JavaPlugin;
import com.hypixel.hytale.server.core.plugin.JavaPluginInit;
import com.hypixel.hytale.server.core.universe.PlayerRef;
import com.hypixel.hytale.server.core.universe.Universe;
import com.hypixel.hytale.server.core.universe.world.World;
import java.util.Collection;
import java.util.UUID;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.RejectedExecutionException;
import java.util.concurrent.ScheduledExecutorService;
import java.util.concurrent.TimeUnit;
import java.util.logging.Level;

/**
 * Server half of hytale-vr. The VR mod inside Hytale on the same PC connects
 * over 127.0.0.1 and reports swings; this plugin resolves them along the
 * hand's own ray with Hytale's block and damage rules.
 */
public final class HytaleVrPlugin extends JavaPlugin {
    private BridgeServer bridge;
    /** Reads files for FILE, so a big one holds up neither the world nor the client's next AIM. */
    private final ExecutorService files = Executors.newSingleThreadExecutor(task -> {
        final Thread thread = new Thread(task, "HytaleVR files");
        thread.setDaemon(true);
        return thread;
    });
    private volatile boolean itemsFailed;
    private volatile boolean headFailed = false;
    /** A failing teleport is asked about many times a second; its cause is logged once. */
    private volatile boolean teleportWarned;
    private volatile boolean moveWarned;
    private volatile boolean moveFailed;
    private final QuickBow quickBow = new QuickBow();
    private PacketFilter bowWatcher;
    private final Strikes strikes = new Strikes();
    private PacketFilter strikeWatcher;
    private volatile boolean strikesFailed;
    /** The mod that last asked where its hand aims, which only the one in the world does. */
    private volatile BridgeServer.Client playing;
    private volatile boolean bowFailed;
    private final AnvilCraft anvil = new AnvilCraft();
    private final Backpack backpack = new Backpack();
    private final BodyPoser body = new BodyPoser();
    private volatile boolean bodyFailed;
    private final BoatOars oars = new BoatOars();
    private final StepGuard steps = new StepGuard();
    private volatile boolean stepsFailed;
    /** Gives a VR player's arms back to Hytale when the mod goes quiet. */
    private final ScheduledExecutorService bodyTimer = Executors.newSingleThreadScheduledExecutor(task -> {
        final Thread thread = new Thread(task, "HytaleVR body");
        thread.setDaemon(true);
        return thread;
    });

    public HytaleVrPlugin(JavaPluginInit init) {
        super(init);
    }

    @Override
    protected void setup() {
        bridge = new BridgeServer(BridgeServer.PORT, this::onConnect, this::onLine, this::info);
        bridge.start();
        try {
            final PlayerPacketWatcher watcher = quickBow::incoming;
            bowWatcher = PacketAdapters.registerInbound(watcher);
        } catch (RuntimeException | LinkageError e) {
            bowFailed = true;  // bows keep Hytale's own draw
            getLogger().at(Level.WARNING).withCause(e).log("VR quick bows are off");
        }
        try {
            final PlayerPacketWatcher watcher = this::watchStrikes;
            strikeWatcher = PacketAdapters.registerInbound(watcher);
        } catch (RuntimeException | LinkageError e) {
            getLogger().at(Level.WARNING).withCause(e).log("VR strikes are off");
        }
        try {
            getEntityStoreRegistry().registerSystem(new MuzzleShots(
                    e -> getLogger().at(Level.WARNING).withCause(e).log("VR bullets start at the eye again")));
        } catch (RuntimeException | LinkageError e) {
            getLogger().at(Level.WARNING).withCause(e).log("VR bullets start at the eye");
        }
        try {
            getEntityStoreRegistry().registerSystem(new Parry(this::onParry,
                    e -> getLogger().at(Level.WARNING).withCause(e).log("VR parrying failed")));
        } catch (RuntimeException | LinkageError e) {
            getLogger().at(Level.WARNING).withCause(e).log("VR parrying is off");
        }
        try {
            getEntityStoreRegistry().registerSystem(new AnvilMenu(
                    e -> getLogger().at(Level.WARNING).withCause(e).log("The benches' own menus open again")));
        } catch (RuntimeException | LinkageError e) {
            getLogger().at(Level.WARNING).withCause(e).log("The benches' own menus still open");
        }
        try {
            oars.register();
        } catch (RuntimeException | LinkageError e) {
            getLogger().at(Level.WARNING).withCause(e).log("Boats keep Hytale's own oars in VR");
        }
        try {
            body.register();
            bodyTimer.scheduleWithFixedDelay(this::releaseBody, 1, 1, TimeUnit.SECONDS);
        } catch (RuntimeException | LinkageError e) {
            onBodyFailure(e);
        }
        bodyTimer.scheduleWithFixedDelay(this::releaseSteps, 1, 1, TimeUnit.SECONDS);
    }

    @Override
    protected void shutdown() {
        if (bowWatcher != null) PacketAdapters.deregisterInbound(bowWatcher);
        if (strikeWatcher != null) PacketAdapters.deregisterInbound(strikeWatcher);
        if (bridge != null) bridge.close();
        files.shutdownNow();
        bodyTimer.shutdownNow();
    }

    /** Other players see Hytale's own arm movements from then on. */
    private void onBodyFailure(Throwable e) {
        if (!bodyFailed) getLogger().at(Level.WARNING).withCause(e).log("Showing VR hands to other players is off");
        bodyFailed = true;
    }

    private void releaseBody() {
        try {
            final World world = body.staleWorld();
            if (world == null) return;
            world.execute(() -> {
                try {
                    body.releaseStale();
                } catch (RuntimeException | LinkageError e) {
                    onBodyFailure(e);
                }
            });
        } catch (RuntimeException | LinkageError e) {
            onBodyFailure(e);
        }
    }

    /** Hytale's Auto Step-Up works as it always does from then on. */
    private void onStepsFailure(Throwable e) {
        if (!stepsFailed) getLogger().at(Level.WARNING).withCause(e).log("Keeping VR players off benches failed");
        stepsFailed = true;
    }

    private void releaseSteps() {
        try {
            final World world = steps.staleWorld();
            if (world == null) return;
            world.execute(() -> {
                try {
                    steps.releaseStale();
                } catch (RuntimeException | LinkageError e) {
                    onStepsFailure(e);
                }
            });
        } catch (RuntimeException | LinkageError e) {
            onStepsFailure(e);
        }
    }

    /** Tells the mod when its player's game strikes. Never lets a fault near the packet itself. */
    private void watchStrikes(PlayerRef player, Packet packet) {
        final BridgeServer.Client client = playing;
        if (strikesFailed || client == null || !client.isOpen() || !(packet instanceof SyncInteractionChains)) return;
        try {
            if (player == vrPlayer()) strikes.incoming(packet, client::send);
        } catch (RuntimeException | LinkageError e) {
            strikesFailed = true;
            getLogger().at(Level.WARNING).withCause(e).log("VR strikes failed");
        }
    }

    /** Tells the mod that its player's weapon stopped a blow. */
    private void onParry(UUID player) {
        final BridgeServer.Client client = playing;
        final PlayerRef vr = vrPlayer();
        if (client != null && client.isOpen() && vr != null && player.equals(vr.getUuid())) client.send("PARRY");
    }

    private void info(String message) {
        getLogger().at(Level.INFO).log(message);
    }

    private void onConnect(BridgeServer.Client client) {
        client.send("HELLO hytale-vr-plugin 1");
    }

    private void onLine(BridgeServer.Client client, String line) {
        if (line.startsWith("HELLO ")) {
            final String[] parts = line.split(" ");
            if (parts.length < 2) return;
            client.role = parts[1];
            info("VR mod connected (" + client.role + ")");
            return;
        }
        if (line.startsWith("AIM")) {
            final AimMessage aim = AimMessage.parse(line);
            if (aim == null) return;
            playing = client;
            final PlayerRef player = vrPlayer();
            final World world = player != null ? Universe.get().getWorld(player.getWorldUuid()) : null;
            if (world == null) {
                client.send("AIM none none");
                return;
            }
            world.execute(() -> {
                String result;
                try {
                    result = SwingHandler.aim(player, world, aim);
                } catch (RuntimeException e) {
                    result = "none item";
                }
                client.send("AIM " + result);
                giveBow(client, player, result);
                try {
                    HeldItems.send(client, player, world);
                } catch (RuntimeException | LinkageError e) {
                    // The mod keeps drawing what it has; aiming goes on. Once is enough in the log.
                    if (!itemsFailed) getLogger().at(Level.WARNING).withCause(e).log("VR held item failed");
                    itemsFailed = true;
                }
            });
            return;
        }
        if (line.startsWith("OFFHAND ")) {
            final int slot = OffHandLine.parse(line);
            final PlayerRef player = vrPlayer();
            final World world = player != null ? Universe.get().getWorld(player.getWorldUuid()) : null;
            if (slot == OffHandLine.INVALID || world == null) return;
            world.execute(() -> {
                try {
                    OffHand.select(player, world, slot);
                } catch (RuntimeException | LinkageError e) {
                    getLogger().at(Level.WARNING).withCause(e).log("VR off hand switch failed");
                }
            });
            return;
        }
        // "BOW quick" or "BOW own": whether the VR player's bows are drawn as fast as they pull.
        if (line.startsWith("BOW ")) {
            client.quickBow = line.equals("BOW quick");
            final PlayerRef player = vrPlayer();
            if (player == null) return;
            if (!client.quickBow) quickBow.takeBack(player);
            else if (quickBow.givenTo(player)) client.send("BOW quick");  // the link came back
            return;
        }
        if (line.startsWith("FILE ")) {
            final String path = line.substring(5);
            try {
                files.execute(() -> HeldItems.sendFile(client, path));
            } catch (RejectedExecutionException e) {
                client.send(ItemRules.noFile(path));  // shutting down
            }
            return;
        }
        if (line.startsWith("HEAD ")) {
            final HeadMessage head = HeadMessage.parse(line);
            if (head == null) return;
            final PlayerRef player = vrPlayer();
            final World world = player != null ? Universe.get().getWorld(player.getWorldUuid()) : null;
            // No answer means nothing fades.
            if (world == null) return;
            world.execute(() -> {
                try {
                    client.send("HEAD " + HeadCheck.check(player, world, head));
                } catch (RuntimeException | LinkageError e) {
                    // Asked ten times a second, so say it once.
                    if (!headFailed) getLogger().at(Level.WARNING).withCause(e).log("VR head check failed");
                    headFailed = true;
                }
            });
            return;
        }
        if (line.startsWith("BODY ")) {
            final BodyMessage hands = bodyFailed ? null : BodyMessage.parse(line);
            final PlayerRef player = hands != null ? vrPlayer() : null;
            final World world = player != null ? Universe.get().getWorld(player.getWorldUuid()) : null;
            if (world == null) return;
            world.execute(() -> {
                try {
                    body.handle(player, world, hands);
                } catch (RuntimeException | LinkageError e) {
                    onBodyFailure(e);
                }
            });
            return;
        }
        // "STEP stick", "STEP room" or "STEP own": what Hytale may walk the VR player up onto (see StepGuard).
        if (line.startsWith("STEP ")) {
            final PlayerRef player = stepsFailed ? null : vrPlayer();
            final World world = player != null ? Universe.get().getWorld(player.getWorldUuid()) : null;
            if (world == null) return;
            final String how = line.substring(5);
            world.execute(() -> {
                try {
                    steps.handle(player, world, how);
                } catch (RuntimeException | LinkageError e) {
                    onStepsFailure(e);
                }
            });
            return;
        }
        if (line.startsWith("ARC ") || line.startsWith("JUMP ")) {
            final TeleportMessage teleport = TeleportMessage.parse(line);
            if (teleport == null) return;
            final PlayerRef player = vrPlayer();
            final World world = player != null ? Universe.get().getWorld(player.getWorldUuid()) : null;
            if (world == null) {
                client.send(teleport.reply(teleport.jump() ? "no player" : "walk"));
                return;
            }
            world.execute(() -> {
                String result;
                try {
                    result = TeleportHandler.handle(player, world, teleport);
                } catch (RuntimeException | LinkageError e) {
                    // Another Hytale version may lack something this needs: walk instead.
                    if (!teleportWarned) getLogger().at(Level.WARNING).withCause(e).log("VR teleport failed");
                    teleportWarned = true;
                    result = teleport.jump() ? "no error" : "walk";
                }
                client.send(teleport.reply(result));
            });
            return;
        }
        if (line.startsWith("MOVE ")) {
            final MoveMessage move = MoveMessage.parse(line);
            if (move == null) return;
            final PlayerRef player = vrPlayer();
            final World world = player != null ? Universe.get().getWorld(player.getWorldUuid()) : null;
            // No answer means nothing to hold on to.
            if (world == null) return;
            world.execute(() -> {
                String result;
                try {
                    result = MoveHandler.handle(player, world, move);
                } catch (RuntimeException | LinkageError e) {
                    if (!moveWarned) getLogger().at(Level.WARNING).withCause(e).log("VR climbing or swimming failed");
                    moveWarned = true;
                    result = "0 lost 0";
                }
                client.send("MOVE " + move.id() + " " + result);
            });
            return;
        }
        if (line.startsWith("THROW ")) {
            final ThrowMessage thrown = ThrowMessage.parse(line);
            if (thrown == null) return;
            onWorld(client, "THROWN " + thrown.id() + " ", (player, world) -> Throwing.handle(player, world, thrown));
            return;
        }
        if (line.startsWith("CATCH ")) {
            final CatchMessage grab = CatchMessage.parse(line);
            if (grab == null) return;
            onWorld(client, "CATCH " + grab.hand() + " ", (player, world) -> Catching.handle(player, world, grab));
            return;
        }
        if (line.startsWith("USE ")) {
            final UseMessage use = UseMessage.parse(line);
            if (use == null) return;
            onWorld(client, "USE " + use.id() + " ", (player, world) -> HandUse.handle(player, world, use));
            return;
        }
        if (line.startsWith("CRAFT ")) {
            final CraftMessage craft = CraftMessage.parse(line);
            if (craft == null) return;
            onWorld(null, "", (player, world) -> {
                anvil.handle(player, world, craft, client::send);
                return "";
            });
            return;
        }
        if (line.startsWith("PACK ")) {
            final PackMessage pack = PackMessage.parse(line);
            if (pack == null) return;
            onWorld(null, "", (player, world) -> {
                backpack.handle(client, player, world, pack, client::send);
                return "";
            });
            return;
        }
        if (line.startsWith("GUARD ")) {
            final GuardMessage guard = GuardMessage.parse(line);
            if (guard == null) return;
            onWorld(null, "", (player, world) -> {
                Parry.note(player, world, guard);
                return "";
            });
            return;
        }
        if (line.startsWith("ROW ")) {
            final RowMessage row = RowMessage.parse(line);
            if (row == null) return;
            onWorld(row.kind() == RowMessage.Kind.SPLASH ? null : client, "ROW ",
                    (player, world) -> oars.handle(player, world, row));
            return;
        }
        if (line.startsWith("SWING ")) {
            final SwingMessage swing = SwingMessage.parse(line);
            if (swing == null) return;
            final PlayerRef player = vrPlayer();
            final World world = player != null ? Universe.get().getWorld(player.getWorldUuid()) : null;
            if (world == null) {
                client.send("HIT noplayer");
                return;
            }
            world.execute(() -> {
                String result;
                try {
                    result = SwingHandler.handle(player, world, swing);
                } catch (RuntimeException e) {
                    getLogger().at(Level.WARNING).withCause(e).log("VR swing failed");
                    result = "error";
                }
                client.send("HIT " + result);
            });
        }
    }

    /** Something done for the VR player on their world's thread; the word for how it went. */
    private interface Move {
        String make(PlayerRef player, World world);
    }

    /** Makes a move on the world's thread and answers with how it went, unless {@code client} is null. */
    private void onWorld(BridgeServer.Client client, String answer, Move move) {
        final PlayerRef player = vrPlayer();
        final World world = player != null ? Universe.get().getWorld(player.getWorldUuid()) : null;
        if (world == null) {
            if (client != null) client.send(answer + "noplayer");
            return;
        }
        world.execute(() -> {
            String result;
            try {
                result = move.make(player, world);
            } catch (RuntimeException | LinkageError e) {
                // Another Hytale version may lack something this needs. Some come many times a second, so say it once.
                if (!moveFailed) getLogger().at(Level.WARNING).withCause(e).log("VR throwing, catching, parrying, crafting, rowing, grabbing blocks or the backpack failed");
                moveFailed = true;
                result = "error";
            }
            if (client != null) client.send(answer + result);
        });
    }

    /** Makes bows quick once the VR player holds one, by when their game is surely in the world. */
    private void giveBow(BridgeServer.Client client, PlayerRef player, String aim) {
        if (!client.quickBow || bowFailed || quickBow.givenTo(player)) return;
        if (!aim.split(" ", 2)[1].startsWith("bow")) return;
        try {
            quickBow.give(player);
            client.send("BOW quick");
        } catch (RuntimeException | LinkageError e) {
            // Another Hytale version may lack something this needs: bows keep Hytale's own draw.
            bowFailed = true;
            getLogger().at(Level.WARNING).withCause(e).log("VR quick bows failed");
        }
    }

    /**
     * The player wearing the headset: the singleplayer world's owner, or the
     * only player online when the plugin runs on a local dedicated server.
     */
    static PlayerRef vrPlayer() {
        final Universe universe = Universe.get();
        if (universe == null) return null;
        try {
            final UUID owner = SingleplayerModule.getUuid();
            if (owner != null) {
                final PlayerRef player = universe.getPlayer(owner);
                if (player != null) return player;
            }
        } catch (RuntimeException ignored) {
            // Not singleplayer.
        }
        final Collection<PlayerRef> players = universe.getPlayers();
        return players.size() == 1 ? players.iterator().next() : null;
    }
}
