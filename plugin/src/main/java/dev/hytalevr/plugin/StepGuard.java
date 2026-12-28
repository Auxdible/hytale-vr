package dev.hytalevr.plugin;

import com.hypixel.hytale.component.Ref;
import com.hypixel.hytale.component.Store;
import com.hypixel.hytale.protocol.BlockMaterial;
import com.hypixel.hytale.protocol.MovementSettings;
import com.hypixel.hytale.server.core.entity.entities.player.movement.MovementManager;
import com.hypixel.hytale.server.core.modules.entity.component.TransformComponent;
import com.hypixel.hytale.server.core.universe.PlayerRef;
import com.hypixel.hytale.server.core.universe.world.World;
import com.hypixel.hytale.server.core.universe.world.storage.EntityStore;
import org.joml.Vector3d;

/**
 * Keeps Hytale's Auto Step-Up from walking a VR player up onto the bench or
 * chest they came to use. Hytale's client steps up only when the block's side
 * is within AutoJumpObstacleMaxAngle of where the player faces, and takes that
 * angle from the server, so an angle nothing can be within switches it off.
 * Jumping is not affected.
 */
final class StepGuard {
    private static final float NEVER = -1;
    /** Not heard from for this long, the mod is gone. */
    private static final long STALE_NANOS = 1_500_000_000L;

    private PlayerRef kept;
    private World world;
    private float own;  // the angle to give back
    private long heard;

    /**
     * Must run on the player's world thread. "stick" steps up as in Hytale but
     * not onto things to use, "room" (moving in your room) steps up onto
     * nothing, and "own" leaves it to Hytale.
     */
    synchronized void handle(PlayerRef playerRef, World world, String how) {
        final Ref<EntityStore> player = playerRef.getReference();
        if (player == null || !player.isValid()) return;
        final Store<EntityStore> store = world.getEntityStore().getStore();
        heard = System.nanoTime();
        set(playerRef, world, how.equals("room") || (how.equals("stick") && nearUsable(player, store, world)));
    }

    /** Gives Hytale's stepping back once the mod has gone quiet. On the thread of {@link #staleWorld}. */
    synchronized void releaseStale() {
        if (isStale()) set(kept, world, false);
    }

    /** The world to run {@link #releaseStale} on, or null while there's nothing to give back. */
    synchronized World staleWorld() {
        if (!isStale()) return null;
        if (world.isAlive()) return world;
        forget();
        return null;
    }

    private boolean isStale() {
        return kept != null && System.nanoTime() - heard > STALE_NANOS;
    }

    private void forget() {
        kept = null;
        world = null;
    }

    private void set(PlayerRef playerRef, World in, boolean never) {
        final Ref<EntityStore> player = playerRef.getReference();
        final MovementManager manager = player != null && player.isValid()
                ? in.getEntityStore().getStore().getComponent(player, MovementManager.getComponentType()) : null;
        final MovementSettings settings = manager != null ? manager.getSettings() : null;
        if (settings == null) {
            if (!never) forget();
            return;
        }
        // Hytale makes these settings anew at times (another game mode), so
        // what they say counts, not what was last set here.
        final boolean off = settings.autoJumpObstacleMaxAngle == NEVER;
        if (never) {
            if (!off) own = settings.autoJumpObstacleMaxAngle;
            kept = playerRef;
            world = in;
        } else {
            forget();
        }
        if (off == never) return;
        settings.autoJumpObstacleMaxAngle = never ? NEVER : own;
        manager.update(playerRef.getPacketHandler());
    }

    private static boolean nearUsable(Ref<EntityStore> player, Store<EntityStore> store, World world) {
        final TransformComponent transform = store.getComponent(player, TransformComponent.getComponentType());
        if (transform == null) return false;
        final Vector3d at = transform.getPosition();
        final double[] feet = {at.x, at.y, at.z};
        return StepMath.inReach(feet, HeadCheck.boxes(world.getChunkStore(), feet, feet, StepMath.NEAR,
                type -> type.getMaterial() == BlockMaterial.Solid && MoveHandler.usable(type)));
    }
}
