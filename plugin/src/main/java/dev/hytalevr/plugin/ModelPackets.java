package dev.hytalevr.plugin;

import com.hypixel.hytale.protocol.Animation;
import com.hypixel.hytale.protocol.AnimationSet;
import com.hypixel.hytale.protocol.ComponentUpdate;
import com.hypixel.hytale.protocol.EntityUpdate;
import com.hypixel.hytale.protocol.Model;
import com.hypixel.hytale.protocol.ModelUpdate;
import com.hypixel.hytale.protocol.PlayerSkinUpdate;
import com.hypixel.hytale.protocol.Rangef;
import com.hypixel.hytale.protocol.packets.entities.EntityUpdates;
import com.hypixel.hytale.server.core.modules.entity.component.EntityScaleComponent;

/**
 * Models changed for one game. Hytale turns a packet into bytes on the network
 * thread, long after our own error handling, and what fails there disconnects
 * the player it's for with "Internal server error". ModelPacketsTest writes
 * these out as Hytale does.
 */
final class ModelPackets {
    private ModelPackets() {}

    /** An animation set that keeps playing one file. */
    static AnimationSet loop(String name, String path, float blendSeconds) {
        // Without footsteps the list is empty; null can't be sent.
        final Animation animation = new Animation(path, 1, blendSeconds, true, 1, new int[0], 0, 0);
        return new AnimationSet(name, new Animation[] {animation}, new Rangef(2, 10));
    }

    /**
     * The scale to send with an entity's model, as Hytale's own tracker does: 0
     * keeps the model's own size, and anything else replaces it. A boat's model
     * is 2 big, so a 1 here halves it.
     */
    static float scale(EntityScaleComponent own) {
        return own != null ? own.getScale() : 0;
    }

    /** Gives an entity another model in one player's game, along with a skin unless it's null. */
    static EntityUpdates of(int entity, Model model, float scale, PlayerSkinUpdate skin) {
        final ModelUpdate update = new ModelUpdate(model, scale);
        final ComponentUpdate[] updates =
                skin != null ? new ComponentUpdate[] {update, skin} : new ComponentUpdate[] {update};
        return new EntityUpdates(null, new EntityUpdate[] {new EntityUpdate(entity, null, updates)});
    }
}
