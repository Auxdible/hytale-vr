package dev.hytalevr.plugin;

import com.hypixel.hytale.protocol.ChargingInteraction;
import com.hypixel.hytale.protocol.InteractionSyncData;
import com.hypixel.hytale.protocol.Packet;
import com.hypixel.hytale.protocol.UpdateType;
import com.hypixel.hytale.protocol.packets.assets.UpdateInteractions;
import com.hypixel.hytale.protocol.packets.interaction.SyncInteractionChain;
import com.hypixel.hytale.protocol.packets.interaction.SyncInteractionChains;
import com.hypixel.hytale.server.core.modules.interaction.interaction.config.Interaction;
import com.hypixel.hytale.server.core.modules.interaction.interaction.config.RootInteraction;
import com.hypixel.hytale.server.core.modules.interaction.interaction.operation.Operation;
import com.hypixel.hytale.server.core.universe.PlayerRef;
import java.util.HashMap;
import java.util.Locale;
import java.util.Map;

/**
 * Bows that are ready as fast as a hand draws them, for the VR player only.
 *
 * <p>Hytale's client counts how long a bow is drawn and picks the shot from
 * the steps the server gave it. The VR player gets the same steps, but short.
 * The server keeps its own, so what that client says it reached is turned back
 * into them on the way in, and both pick the same shot.
 */
final class QuickBow {
    /** The bows' steps, by the index of the interaction that draws them, as the VR player's client has them. */
    private record Given(PlayerRef player, Map<Integer, BowSteps> steps) {}

    private volatile Given given;

    boolean givenTo(PlayerRef player) {
        final Given now = given;
        return now != null && now.player == player;
    }

    /** Hands the player the short steps. */
    void give(PlayerRef player) {
        final Map<Integer, BowSteps> steps = new HashMap<>();
        final Map<Integer, com.hypixel.hytale.protocol.Interaction> changed = new HashMap<>();
        for (Map.Entry<Integer, ChargingInteraction> bow : draws().entrySet()) {
            final BowSteps own = steps(bow.getValue());
            final Map<Float, Integer> next = new HashMap<>();
            bow.getValue().chargedNext.forEach((step, shot) -> next.put(own.quick(step), shot));
            // Hytale keeps and shares the packet it made, so change a copy.
            final ChargingInteraction quick = new ChargingInteraction(bow.getValue());
            quick.chargedNext = next;
            steps.put(bow.getKey(), own);
            changed.put(bow.getKey(), quick);
        }
        given = new Given(player, steps);
        if (!changed.isEmpty())
            player.getPacketHandler().writeNoCache(new UpdateInteractions(UpdateType.AddOrUpdate, changed));
    }

    /** Hands the player Hytale's own steps again. */
    void takeBack(PlayerRef player) {
        if (!givenTo(player)) return;
        given = null;
        final Map<Integer, com.hypixel.hytale.protocol.Interaction> own = new HashMap<>(draws());
        if (!own.isEmpty())
            player.getPacketHandler().writeNoCache(new UpdateInteractions(UpdateType.AddOrUpdate, own));
    }

    /** Sees each packet before Hytale's server does. */
    void incoming(PlayerRef player, Packet packet) {
        final Given now = given;
        if (now == null || now.player != player || !(packet instanceof SyncInteractionChains chains)) return;
        turnBack(now, chains.updates);
    }

    private static void turnBack(Given now, SyncInteractionChain[] chains) {
        if (chains == null) return;
        for (SyncInteractionChain chain : chains) {
            if (chain == null) continue;
            turnBack(now, chain.newForks);
            if (chain.interactionData == null) continue;
            for (InteractionSyncData data : chain.interactionData) {
                // Below 0 it's still drawn, or was called off.
                if (data == null || data.chargeValue <= 0) continue;
                final BowSteps steps = now.steps.get(drawnBy(data));
                if (steps != null) data.chargeValue = steps.reached(data.chargeValue);
            }
        }
    }

    /** The index of the interaction this is about, or -1. */
    private static int drawnBy(InteractionSyncData data) {
        final Interaction interaction = interaction(data);
        return interaction == null ? -1 : Interaction.getAssetMap().getIndexOrDefault(interaction.getId(), -1);
    }

    /** The interaction this is about, or null. */
    static Interaction interaction(InteractionSyncData data) {
        final RootInteraction root = RootInteraction.getAssetMap().getAsset(data.rootInteraction);
        if (root == null || data.operationCounter < 0) return null;
        Operation operation = root.getOperation(data.operationCounter);
        for (int depth = 0; operation != null && depth < 8; ++depth) {
            if (operation instanceof Interaction interaction) return interaction;
            operation = operation.getInnerOperation();
        }
        return null;
    }

    /** Every interaction that draws a bow, Hytale's and other mods', by index. */
    private static Map<Integer, ChargingInteraction> draws() {
        final Map<Integer, ChargingInteraction> draws = new HashMap<>();
        for (String id : Interaction.getAssetMap().getAssetMap().keySet()) {
            final String name = id.toLowerCase(Locale.ROOT);
            if (!HeldKinds.isBow(name) || name.contains("crossbow")) continue;
            final int index = Interaction.getAssetMap().getIndexOrDefault(id, -1);
            final Interaction interaction = index >= 0 ? Interaction.getAssetMap().getAsset(index) : null;
            if (interaction != null && interaction.toPacket() instanceof ChargingInteraction draw
                    && draw.chargedNext != null && !draw.chargedNext.isEmpty()) draws.put(index, draw);
        }
        return draws;
    }

    private static BowSteps steps(ChargingInteraction draw) {
        final float[] at = new float[draw.chargedNext.size()];
        int i = 0;
        for (float step : draw.chargedNext.keySet()) at[i++] = step;
        return new BowSteps(at);
    }
}
