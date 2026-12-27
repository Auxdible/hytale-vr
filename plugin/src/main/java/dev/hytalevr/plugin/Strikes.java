package dev.hytalevr.plugin;

import com.hypixel.hytale.protocol.InteractionSyncData;
import com.hypixel.hytale.protocol.InteractionType;
import com.hypixel.hytale.protocol.Packet;
import com.hypixel.hytale.protocol.StabSelector;
import com.hypixel.hytale.protocol.packets.interaction.SyncInteractionChain;
import com.hypixel.hytale.protocol.packets.interaction.SyncInteractionChains;
import com.hypixel.hytale.server.core.modules.interaction.interaction.config.Interaction;
import com.hypixel.hytale.server.core.modules.interaction.interaction.config.none.SelectInteraction;
import java.util.function.Consumer;

/**
 * Tells the mod when the VR player's game strikes: "STRIKE cut" or "STRIKE
 * stab", with " hit" once it has hit something. The mod can't see that by
 * itself: a held trigger goes on mining, and a charged move can go off before
 * the trigger is let go.
 */
final class Strikes {
    private final StrikeLog log = new StrikeLog();

    /** Sees each packet before Hytale's server does. */
    void incoming(Packet packet, Consumer<String> tell) {
        if (packet instanceof SyncInteractionChains chains) look(chains.updates, tell);
    }

    private void look(SyncInteractionChain[] chains, Consumer<String> tell) {
        if (chains == null) return;
        for (SyncInteractionChain chain : chains) {
            if (chain == null) continue;
            look(chain.newForks, tell);
            if (chain.interactionData == null || chain.interactionType != InteractionType.Primary) continue;
            for (int i = 0; i < chain.interactionData.length; ++i) {
                final InteractionSyncData data = chain.interactionData[i];
                if (data == null || !(QuickBow.interaction(data) instanceof SelectInteraction select)) continue;
                final boolean stab =
                        select.toPacket() instanceof com.hypixel.hytale.protocol.SelectInteraction sent
                                && sent.selector instanceof StabSelector;
                final String line = log.see(chain.chainId, chain.operationBaseIndex + i, stab,
                        data.hitEntities != null && data.hitEntities.length > 0);
                if (line != null) tell.accept(line);
            }
        }
    }
}
