package dev.hytalevr.plugin;

import com.hypixel.hytale.component.AddReason;
import com.hypixel.hytale.component.Holder;
import com.hypixel.hytale.component.Ref;
import com.hypixel.hytale.component.RemoveReason;
import com.hypixel.hytale.component.Store;
import com.hypixel.hytale.component.query.Query;
import com.hypixel.hytale.component.system.HolderSystem;
import com.hypixel.hytale.math.vector.Transform;
import com.hypixel.hytale.server.core.entity.entities.ProjectileComponent;
import com.hypixel.hytale.server.core.modules.entity.component.TransformComponent;
import com.hypixel.hytale.server.core.universe.world.storage.EntityStore;
import com.hypixel.hytale.server.core.util.TargetUtil;
import java.util.Map;
import java.util.UUID;
import java.util.concurrent.ConcurrentHashMap;
import java.util.function.Consumer;
import org.joml.Vector3d;

/**
 * Lets the bullets of a VR player's gun leave along its barrel. Hytale starts
 * them at the eye, so they came from above the gun.
 */
final class MuzzleShots extends HolderSystem<EntityStore> {
    /** Older than this, a barrel isn't where the gun is anymore. */
    private static final long FRESH_NANOS = 500_000_000L;

    /** Where a player's barrel is: a point on its line at the hand, seen from the eye, and its way. */
    private record Barrel(double[] fromEye, double[] way, long at) {}

    private static final Map<UUID, Barrel> BARRELS = new ConcurrentHashMap<>();

    private final Consumer<Throwable> onFailure;
    private volatile boolean failed;

    /** @param onFailure told once, when bullets go back to Hytale's own start */
    MuzzleShots(Consumer<Throwable> onFailure) {
        this.onFailure = onFailure;
    }

    /** The player points a gun: {@code fromEye} is where, from the eye, {@code way} a unit direction. */
    static void point(UUID player, double[] fromEye, double[] way) {
        BARRELS.put(player, new Barrel(fromEye, way, System.nanoTime()));
    }

    /** The player holds no gun, or can't shoot past what it's stuck in. */
    static void lower(UUID player) {
        BARRELS.remove(player);
    }

    @Override
    public Query<EntityStore> getQuery() {
        return ProjectileComponent.getComponentType();
    }

    @Override
    public void onEntityAdd(Holder<EntityStore> holder, AddReason reason, Store<EntityStore> store) {
        if (failed || reason != AddReason.SPAWN) return;
        try {
            fromBarrel(holder, store);
        } catch (RuntimeException | LinkageError e) {
            failed = true;
            onFailure.accept(e);
        }
    }

    @Override
    public void onEntityRemoved(Holder<EntityStore> holder, RemoveReason reason, Store<EntityStore> store) {}

    private static void fromBarrel(Holder<EntityStore> holder, Store<EntityStore> store) {
        final ProjectileComponent bullet = holder.getComponent(ProjectileComponent.getComponentType());
        final TransformComponent transform = holder.getComponent(TransformComponent.getComponentType());
        if (bullet == null || transform == null || bullet.getCreatorUuid() == null) return;
        final Barrel barrel = BARRELS.get(bullet.getCreatorUuid());
        if (barrel == null || System.nanoTime() - barrel.at > FRESH_NANOS) return;
        // The look of this very moment: the camera turns to the target just for the shot.
        final Ref<EntityStore> player = store.getExternalData().getRefFromUUID(bullet.getCreatorUuid());
        final Transform view = player != null && player.isValid() ? TargetUtil.getLook(player, store) : null;
        if (view == null) return;
        final Vector3d eye = view.getPosition(), look = view.getDirection();
        final Vector3d velocity = bullet.getSimplePhysicsProvider().getVelocity();
        final double[] turned = RayMath.turnShot(new double[] {velocity.x, velocity.y, velocity.z},
                new double[] {look.x, look.y, look.z}, barrel.way);
        if (turned == null) return;
        // As far ahead of the hand as Hytale starts it ahead of the eye, which is about a barrel's length.
        final double ahead = Math.min(1.0, transform.getPosition().distance(eye));
        transform.setPosition(new Vector3d(eye.x + barrel.fromEye[0] + barrel.way[0] * ahead,
                eye.y + barrel.fromEye[1] + barrel.way[1] * ahead, eye.z + barrel.fromEye[2] + barrel.way[2] * ahead));
        bullet.getSimplePhysicsProvider().setVelocity(new Vector3d(turned[0], turned[1], turned[2]));
    }
}
