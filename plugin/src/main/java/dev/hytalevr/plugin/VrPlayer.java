package dev.hytalevr.plugin;

import com.hypixel.hytale.server.core.universe.PlayerRef;

/** One player in a headset, with all that has to be remembered for them alone. */
final class VrPlayer {
    final PlayerRef ref;
    /** Their mod, once it asked where the hand aims, which only the one in the world does. */
    volatile BridgeServer.Client playing;
    final QuickBow quickBow = new QuickBow();
    final Strikes strikes = new Strikes();
    final AnvilCraft anvil = new AnvilCraft();
    final ChestWatch chest = new ChestWatch();
    final Backpack backpack = new Backpack(chest);
    final BodyPoser body = new BodyPoser();
    final BoatOars oars = new BoatOars();
    final StepGuard steps = new StepGuard();
    final MoveHandler moves = new MoveHandler();
    final TeleportHandler teleports = new TeleportHandler();
    private final ThrowPace swings = new ThrowPace();

    VrPlayer(PlayerRef ref) {
        this.ref = ref;
    }

    /** Whether a swing may hit now. */
    synchronized boolean maySwing() {
        return swings.takeSwing(System.nanoTime() * 1e-9);
    }

    /** Tells their mod something it didn't ask for. */
    void tell(String line) {
        final BridgeServer.Client client = playing;
        if (client != null) client.send(line);
    }
}
