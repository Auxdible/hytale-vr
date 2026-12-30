package dev.hytalevr.plugin;

import com.hypixel.hytale.component.Ref;
import com.hypixel.hytale.protocol.Packet;
import com.hypixel.hytale.protocol.packets.interaction.SyncInteractionChains;
import com.hypixel.hytale.server.core.event.events.player.PlayerDisconnectEvent;
import com.hypixel.hytale.server.core.event.events.player.PlayerReadyEvent;
import com.hypixel.hytale.server.core.io.adapter.PacketAdapters;
import com.hypixel.hytale.server.core.io.adapter.PacketFilter;
import com.hypixel.hytale.server.core.io.adapter.PlayerPacketFilter;
import com.hypixel.hytale.server.core.io.adapter.PlayerPacketWatcher;
import com.hypixel.hytale.server.core.modules.singleplayer.SingleplayerModule;
import com.hypixel.hytale.server.core.plugin.JavaPlugin;
import com.hypixel.hytale.server.core.plugin.JavaPluginInit;
import com.hypixel.hytale.server.core.universe.PlayerRef;
import com.hypixel.hytale.server.core.universe.Universe;
import com.hypixel.hytale.server.core.universe.world.World;
import com.hypixel.hytale.server.core.universe.world.storage.EntityStore;
import java.util.Collection;
import java.util.Map;
import java.util.UUID;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.RejectedExecutionException;
import java.util.concurrent.ScheduledExecutorService;
import java.util.concurrent.TimeUnit;
import java.util.logging.Level;

/**
 * Server half of hytale-vr. The VR mod inside Hytale on the same PC connects
 * over 127.0.0.1 and reports swings; this plugin resolves them along the
 * hand's own ray with Hytale's block and damage rules. The mods of players who
 * join from elsewhere do the same through the game's connection.
 */
public final class HytaleVrPlugin extends JavaPlugin {
    private BridgeServer bridge;
    private final GameLink games = new GameLink(this::onLine);
    private PacketFilter gameLines;
    /** Everyone in a headset. */
    private final Map<UUID, VrPlayer> players = new ConcurrentHashMap<>();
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
    private PacketFilter bowWatcher;
    private PacketFilter strikeWatcher;
    private PacketFilter chestFilter;
    private volatile boolean strikesFailed;
    private volatile boolean chestsFailed;
    private volatile boolean bowFailed;
    private volatile boolean bodyFailed;
    private volatile boolean stepsFailed;
    /** Gives Auto Step-Up back to Hytale when the mod goes quiet. */
    private final ScheduledExecutorService stepTimer = Executors.newSingleThreadScheduledExecutor(task -> {
        final Thread thread = new Thread(task, "HytaleVR steps");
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
            final PlayerPacketWatcher watcher = (player, packet) -> {
                final VrPlayer vr = known(player);
                if (vr != null) vr.quickBow.incoming(player, packet);
            };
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
            getEntityStoreRegistry().registerSystem(new HandChest.Used(this::known,
                    e -> getLogger().at(Level.WARNING).withCause(e).log("Chests open on Hytale's own screen again")));
            final PlayerPacketFilter filter = this::keepsChest;
            chestFilter = PacketAdapters.registerOutbound(filter);
        } catch (RuntimeException | LinkageError e) {
            getLogger().at(Level.WARNING).withCause(e).log("Chests open on Hytale's own screen in VR");
        }
        try {
            BoatOars.register();
        } catch (RuntimeException | LinkageError e) {
            getLogger().at(Level.WARNING).withCause(e).log("Boats keep Hytale's own oars in VR");
        }
        try {
            BodyPoser.register();
            getEntityStoreRegistry().registerSystem(new BodyPoser.Ticks(player -> {
                final VrPlayer vr = known(player);
                return vr != null ? vr.body : null;
            }, this::onBodyFailure));
        } catch (RuntimeException | LinkageError e) {
            onBodyFailure(e);
        }
        try {
            final PlayerPacketFilter filter = games::incoming;
            gameLines = PacketAdapters.registerInbound(filter);
            getEventRegistry().registerGlobal(PlayerReadyEvent.class, this::onReady);
        } catch (RuntimeException | LinkageError e) {
            getLogger().at(Level.WARNING).withCause(e).log("VR works only for the player on this PC");
        }
        getEventRegistry().register(PlayerDisconnectEvent.class, event -> {
            final PlayerRef left = event.getPlayerRef();
            games.leave(left);
            players.computeIfPresent(left.getUuid(), (id, vr) -> vr.ref == left ? null : vr);
        });
        stepTimer.scheduleWithFixedDelay(this::releaseSteps, 1, 1, TimeUnit.SECONDS);
    }

    @Override
    protected void shutdown() {
        if (bowWatcher != null) PacketAdapters.deregisterInbound(bowWatcher);
        if (strikeWatcher != null) PacketAdapters.deregisterInbound(strikeWatcher);
        if (chestFilter != null) PacketAdapters.deregisterOutbound(chestFilter);
        if (gameLines != null) PacketAdapters.deregisterInbound(gameLines);
        if (bridge != null) bridge.close();
        files.shutdownNow();
        stepTimer.shutdownNow();
    }

    /** Other players see Hytale's own arm movements from then on. */
    private void onBodyFailure(Throwable e) {
        if (!bodyFailed) getLogger().at(Level.WARNING).withCause(e).log("Showing VR hands to other players is off");
        bodyFailed = true;
    }

    /** Hytale's Auto Step-Up works as it always does from then on. */
    private void onStepsFailure(Throwable e) {
        if (!stepsFailed) getLogger().at(Level.WARNING).withCause(e).log("Keeping VR players off benches failed");
        stepsFailed = true;
    }

    private void releaseSteps() {
        try {
            for (VrPlayer player : players.values()) {
                final World world = player.steps.staleWorld();
                if (world == null) continue;
                world.execute(() -> {
                    try {
                        player.steps.releaseStale();
                    } catch (RuntimeException | LinkageError e) {
                        onStepsFailure(e);
                    }
                });
            }
        } catch (RuntimeException | LinkageError e) {
            onStepsFailure(e);
        }
    }

    /** Tells the mod when its player's game strikes. Never lets a fault near the packet itself. */
    private void watchStrikes(PlayerRef player, Packet packet) {
        if (strikesFailed || !(packet instanceof SyncInteractionChains)) return;
        final VrPlayer vr = known(player);
        if (vr == null) return;
        try {
            vr.strikes.incoming(packet, vr::tell);
        } catch (RuntimeException | LinkageError e) {
            strikesFailed = true;
            getLogger().at(Level.WARNING).withCause(e).log("VR strikes failed");
        }
    }

    /** Whether a packet about a chest stays away from a game whose player goes through it by hand. */
    private boolean keepsChest(PlayerRef player, Packet packet) {
        if (player == null || chestsFailed) return false;
        final VrPlayer vr = known(player);
        if (vr == null) return false;
        try {
            return HandChest.keeps(vr, packet);
        } catch (RuntimeException | LinkageError e) {
            chestsFailed = true;
            getLogger().at(Level.WARNING).withCause(e).log("Chests by hand failed");
            return false;
        }
    }

    /** Tells the mod that its player's weapon stopped a blow. */
    private void onParry(UUID player) {
        final VrPlayer vr = players.get(player);
        if (vr != null) vr.tell("PARRY");
    }

    /** Someone is in a world: whoever isn't on this PC may have the mod too. */
    private void onReady(PlayerReadyEvent event) {
        final Ref<EntityStore> ref = event.getPlayerRef();
        final PlayerRef player = ref != null && ref.isValid()
                ? ref.getStore().getComponent(ref, PlayerRef.getComponentType()) : null;
        if (player == null || SingleplayerModule.isOwner(player)) return;
        GameLink.invite(player);
    }

    /** The headset player this is, or null. */
    private VrPlayer known(PlayerRef player) {
        final VrPlayer vr = players.get(player.getUuid());
        return vr != null && vr.ref == player ? vr : null;
    }

    /** The player whose mod this is, or null while they aren't in the game. */
    private VrPlayer playerOf(BridgeServer.Client client) {
        final PlayerRef player = client.player != null ? client.player : vrPlayer();
        if (player == null) return null;
        final VrPlayer vr = known(player);
        // One who joined again starts anew.
        return vr != null ? vr
                : players.compute(player.getUuid(), (id, old) -> old != null && old.ref == player ? old : new VrPlayer(player));
    }

    private static World worldOf(VrPlayer vr) {
        return vr != null ? Universe.get().getWorld(vr.ref.getWorldUuid()) : null;
    }

    private void info(String message) {
        getLogger().at(Level.INFO).log(message);
    }

    private void onConnect(BridgeServer.Client client) {
        client.send(Release.hello());
    }

    private void onLine(BridgeServer.Client client, String line) {
        if (line.startsWith("HELLO ")) {
            final String[] parts = line.split(" ");
            if (parts.length < 2) return;
            client.role = parts[1];
            info(client.player != null ? "VR mod connected (" + client.player.getUsername() + ")" : "VR mod connected (" + client.role + ")");
            if (client.player != null) client.send(Release.hello());
            return;
        }
        if (line.startsWith("AIM")) {
            final AimMessage aim = AimMessage.parse(line);
            if (aim == null) return;
            final VrPlayer vr = playerOf(client);
            final World world = worldOf(vr);
            if (world == null) {
                client.send("AIM none none");
                return;
            }
            vr.playing = client;
            world.execute(() -> {
                String result;
                try {
                    result = SwingHandler.aim(vr.ref, world, aim);
                } catch (RuntimeException e) {
                    result = "none item";
                }
                client.send("AIM " + result);
                giveBow(client, vr, result);
                try {
                    HeldItems.send(client, vr.ref, world);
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
            final VrPlayer vr = playerOf(client);
            final World world = worldOf(vr);
            if (slot == OffHandLine.INVALID || world == null) return;
            world.execute(() -> {
                try {
                    OffHand.select(vr.ref, world, slot);
                } catch (RuntimeException | LinkageError e) {
                    getLogger().at(Level.WARNING).withCause(e).log("VR off hand switch failed");
                }
            });
            return;
        }
        // "BOW quick" or "BOW own": whether the VR player's bows are drawn as fast as they pull.
        if (line.startsWith("BOW ")) {
            client.quickBow = line.equals("BOW quick");
            final VrPlayer vr = playerOf(client);
            if (vr == null) return;
            if (!client.quickBow) vr.quickBow.takeBack(vr.ref);
            else if (vr.quickBow.givenTo(vr.ref)) client.send("BOW quick");  // the link came back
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
            final VrPlayer vr = playerOf(client);
            final World world = worldOf(vr);
            // No answer means nothing fades.
            if (world == null) return;
            world.execute(() -> {
                try {
                    client.send("HEAD " + HeadCheck.check(vr.ref, world, head));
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
            final VrPlayer vr = hands != null ? playerOf(client) : null;
            if (vr != null) vr.body.hear(vr.ref, hands);
            return;
        }
        // "STEP stick", "STEP room" or "STEP own": what Hytale may walk the VR player up onto (see StepGuard).
        if (line.startsWith("STEP ")) {
            final VrPlayer vr = stepsFailed ? null : playerOf(client);
            final World world = worldOf(vr);
            if (world == null) return;
            final String how = line.substring(5);
            world.execute(() -> {
                try {
                    vr.steps.handle(vr.ref, world, how);
                } catch (RuntimeException | LinkageError e) {
                    onStepsFailure(e);
                }
            });
            return;
        }
        if (line.startsWith("ARC ") || line.startsWith("JUMP ")) {
            final TeleportMessage teleport = TeleportMessage.parse(line);
            if (teleport == null) return;
            final VrPlayer vr = playerOf(client);
            final World world = worldOf(vr);
            if (world == null) {
                client.send(teleport.reply(teleport.jump() ? "no player" : "walk"));
                return;
            }
            world.execute(() -> {
                String result;
                try {
                    result = vr.teleports.handle(vr.ref, world, teleport);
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
            final VrPlayer vr = playerOf(client);
            final World world = worldOf(vr);
            // No answer means nothing to hold on to.
            if (world == null) return;
            world.execute(() -> {
                String result;
                try {
                    result = vr.moves.handle(vr.ref, world, move);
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
            onWorld(client, "THROWN " + thrown.id() + " ", (vr, world) -> Throwing.handle(vr.ref, world, thrown));
            return;
        }
        if (line.startsWith("CATCH ")) {
            final CatchMessage grab = CatchMessage.parse(line);
            if (grab == null) return;
            onWorld(client, "CATCH " + grab.hand() + " ", (vr, world) -> Catching.handle(vr.ref, world, grab));
            return;
        }
        if (line.startsWith("USE ")) {
            final UseMessage use = UseMessage.parse(line);
            if (use == null) return;
            onWorld(client, "USE " + use.id() + " ", (vr, world) -> HandUse.handle(vr.ref, world, use));
            return;
        }
        if (line.startsWith("CRAFT ")) {
            final CraftMessage craft = CraftMessage.parse(line);
            if (craft == null) return;
            onWorld(client, null, (vr, world) -> {
                vr.anvil.handle(vr.ref, world, craft, client::send);
                return "";
            });
            return;
        }
        if (line.startsWith("PACK ")) {
            final String search = PackMessage.search(line);
            if (search != null) {
                onWorld(client, null, (vr, world) -> {
                    vr.backpack.search(client, search);
                    return "";
                });
                return;
            }
            final PackMessage pack = PackMessage.parse(line);
            if (pack == null) return;
            onWorld(client, null, (vr, world) -> {
                vr.backpack.handle(client, vr.ref, world, pack, client::send);
                return "";
            });
            return;
        }
        if (line.startsWith("GUARD ")) {
            final GuardMessage guard = GuardMessage.parse(line);
            if (guard == null) return;
            onWorld(client, null, (vr, world) -> {
                Parry.note(vr.ref, world, guard);
                return "";
            });
            return;
        }
        if (line.startsWith("ROW ")) {
            final RowMessage row = RowMessage.parse(line);
            if (row == null) return;
            onWorld(client, row.kind() == RowMessage.Kind.SPLASH ? null : "ROW ",
                    (vr, world) -> vr.oars.handle(vr.ref, world, row));
            return;
        }
        if (line.startsWith("SWING ")) {
            final SwingMessage swing = SwingMessage.parse(line);
            if (swing == null) return;
            final VrPlayer vr = playerOf(client);
            final World world = worldOf(vr);
            if (world == null) {
                client.send("HIT noplayer");
                return;
            }
            if (!vr.maySwing()) {
                client.send("HIT miss");
                return;
            }
            world.execute(() -> {
                String result;
                try {
                    result = SwingHandler.handle(vr.ref, world, swing);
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
        String make(VrPlayer vr, World world);
    }

    /** Makes a move on the world's thread and answers with how it went, unless {@code answer} is null. */
    private void onWorld(BridgeServer.Client client, String answer, Move move) {
        final VrPlayer vr = playerOf(client);
        final World world = worldOf(vr);
        if (world == null) {
            if (answer != null) client.send(answer + "noplayer");
            return;
        }
        world.execute(() -> {
            String result;
            try {
                result = move.make(vr, world);
            } catch (RuntimeException | LinkageError e) {
                // Another Hytale version may lack something this needs. Some come many times a second, so say it once.
                if (!moveFailed) getLogger().at(Level.WARNING).withCause(e).log("VR throwing, catching, parrying, crafting, rowing, grabbing blocks or the backpack failed");
                moveFailed = true;
                result = "error";
            }
            if (answer != null) client.send(answer + result);
        });
    }

    /** Makes bows quick once the VR player holds one, by when their game is surely in the world. */
    private void giveBow(BridgeServer.Client client, VrPlayer vr, String aim) {
        if (!client.quickBow || bowFailed || vr.quickBow.givenTo(vr.ref)) return;
        if (!aim.split(" ", 2)[1].startsWith("bow")) return;
        try {
            vr.quickBow.give(vr.ref);
            client.send("BOW quick");
        } catch (RuntimeException | LinkageError e) {
            // Another Hytale version may lack something this needs: bows keep Hytale's own draw.
            bowFailed = true;
            getLogger().at(Level.WARNING).withCause(e).log("VR quick bows failed");
        }
    }

    /**
     * The player wearing the headset on this PC: the singleplayer world's owner, or the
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
