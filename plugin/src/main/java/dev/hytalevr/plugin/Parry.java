package dev.hytalevr.plugin;

import com.hypixel.hytale.component.ArchetypeChunk;
import com.hypixel.hytale.component.CommandBuffer;
import com.hypixel.hytale.component.Ref;
import com.hypixel.hytale.component.Store;
import com.hypixel.hytale.component.SystemGroup;
import com.hypixel.hytale.component.query.Query;
import com.hypixel.hytale.math.shape.Box;
import com.hypixel.hytale.math.vector.Transform;
import com.hypixel.hytale.protocol.SoundCategory;
import com.hypixel.hytale.server.core.asset.type.soundevent.config.SoundEvent;
import com.hypixel.hytale.server.core.entity.knockback.KnockbackComponent;
import com.hypixel.hytale.server.core.modules.entity.component.BoundingBox;
import com.hypixel.hytale.server.core.modules.entity.component.TransformComponent;
import com.hypixel.hytale.server.core.modules.entity.damage.Damage;
import com.hypixel.hytale.server.core.modules.entity.damage.DamageCause;
import com.hypixel.hytale.server.core.modules.entity.damage.DamageEventSystem;
import com.hypixel.hytale.server.core.modules.entity.damage.DamageModule;
import com.hypixel.hytale.server.core.universe.PlayerRef;
import com.hypixel.hytale.server.core.universe.world.ParticleUtil;
import com.hypixel.hytale.server.core.universe.world.SoundUtil;
import com.hypixel.hytale.server.core.universe.world.World;
import com.hypixel.hytale.server.core.universe.world.storage.EntityStore;
import com.hypixel.hytale.server.core.util.TargetUtil;
import java.util.Map;
import java.util.UUID;
import java.util.concurrent.ConcurrentHashMap;
import java.util.function.Consumer;
import org.joml.Vector3d;

/**
 * Stops a blow that a VR player's moving weapon or shield met. Holding one
 * still in front of you is Hytale's own guard, and costs stamina as ever.
 */
final class Parry extends DamageEventSystem {
    /** How long after your weapon was there a blow still counts as met. */
    private static final long FRESH_NANOS = 250_000_000L;
    /** One parry at a time, or waving a sword would stop a whole crowd. */
    private static final long REST_NANOS = 500_000_000L;
    /** As many moments of each hand as fit in FRESH_NANOS. */
    private static final int KEPT = 8;

    /** One hand's weapon at one moment, in the world. */
    private record Moment(double[] hand, double[] way, double reach, double width, double[] motion, long at) {}

    private static final class Guard {
        final Moment[] moments = new Moment[KEPT * 2];
        int next;
        /** A parry's rest is over by then. */
        long restUntil = System.nanoTime();
    }

    private static final Map<UUID, Guard> GUARDS = new ConcurrentHashMap<>();

    private final Consumer<UUID> onParry;
    private final Consumer<Throwable> onFailure;
    private boolean failed;

    /**
     * @param onParry   told whose weapon stopped a blow
     * @param onFailure told once, when blows can't be parried anymore
     */
    Parry(Consumer<UUID> onParry, Consumer<Throwable> onFailure) {
        this.onParry = onParry;
        this.onFailure = onFailure;
    }

    /** Remembers where a moving weapon is. Must run on the player's world thread. */
    static void note(PlayerRef playerRef, World world, GuardMessage message) {
        final Ref<EntityStore> player = playerRef.getReference();
        if (player == null || !player.isValid()) return;
        final Transform look = TargetUtil.getLook(player, world.getEntityStore().getStore());
        if (look == null) return;
        final Vector3d eye = look.getPosition(), facing = look.getDirection();
        final AxisMapping mapping = SwingHandler.axes(playerRef, message.look(), RayMath.normalize(facing.x, facing.y, facing.z));
        if (mapping == null) return;
        final double[] offset = mapping.apply(message.origin());
        final Guard guard = GUARDS.computeIfAbsent(playerRef.getUuid(), id -> new Guard());
        guard.moments[guard.next++ % guard.moments.length] = new Moment(
                new double[] {eye.x + offset[0], eye.y + offset[1], eye.z + offset[2]},
                mapping.apply(message.direction()), message.reach(), message.width(),
                mapping.apply(message.motion()), System.nanoTime());
    }

    @Override
    public SystemGroup<EntityStore> getGroup() {
        return DamageModule.get().getFilterDamageGroup();
    }

    @Override
    public Query<EntityStore> getQuery() {
        return PlayerRef.getComponentType();
    }

    @Override
    public void handle(int index, ArchetypeChunk<EntityStore> chunk, Store<EntityStore> store,
                       CommandBuffer<EntityStore> commands, Damage damage) {
        if (failed || damage.isCancelled() || damage.getAmount() <= 0) return;
        try {
            parry(chunk.getReferenceTo(index), commands, damage);
        } catch (RuntimeException | LinkageError e) {
            failed = true;
            onFailure.accept(e);
        }
    }

    private void parry(Ref<EntityStore> player, CommandBuffer<EntityStore> commands, Damage damage) {
        final PlayerRef playerRef = commands.getComponent(player, PlayerRef.getComponentType());
        final Guard guard = playerRef != null ? GUARDS.get(playerRef.getUuid()) : null;
        final long now = System.nanoTime();
        if (guard == null || now - guard.restUntil < 0 || !isBlow(damage)) return;
        final double[] source = sourceOf(player, commands, damage);
        final double[] chest = middleOf(player, commands, 0.65);
        if (source == null || chest == null) return;
        for (Moment moment : guard.moments) {
            if (moment == null || now - moment.at > FRESH_NANOS) continue;
            final double[] met = ParryMath.meets(chest, source, moment.hand, moment.way, moment.reach, moment.width,
                    moment.motion);
            if (met == null) continue;
            guard.restUntil = now + REST_NANOS;
            damage.setCancelled(true);
            damage.putMetaObject(Damage.BLOCKED, Boolean.TRUE);
            if (damage.getIfPresentMetaObject(Damage.KNOCKBACK_COMPONENT) != null)
                commands.tryRemoveComponent(player, KnockbackComponent.getComponentType());
            onParry.accept(playerRef.getUuid());
            // What Hytale's own shields show and sound like.
            final Vector3d at = new Vector3d(met[0], met[1], met[2]);
            ParticleUtil.spawnParticleEffect("Shield_Block", at, commands);
            final int sound = SoundEvent.getAssetMap().getIndex("SFX_Shield_T2_Impact");
            if (sound > 0) SoundUtil.playSoundEvent3d(sound, SoundCategory.SFX, at, commands);
            return;
        }
    }

    /** Whether it's something a weapon can stop: a strike or a shot, not fire, poison or a fall. */
    private static boolean isBlow(Damage damage) {
        if (!(damage.getSource() instanceof Damage.EntitySource) || damage.getSource() instanceof Damage.EntityEffectSource)
            return false;
        final DamageCause cause = damage.getCause();
        if (cause == null) return false;
        return stops(cause.getId()) || stops(cause.getInherits());
    }

    private static boolean stops(String cause) {
        return "Physical".equals(cause) || "Projectile".equals(cause);
    }

    /** Where the blow comes from: the shot itself, else who strikes. */
    private static double[] sourceOf(Ref<EntityStore> player, CommandBuffer<EntityStore> commands, Damage damage) {
        final Ref<EntityStore> source = damage.getSource() instanceof Damage.EntitySource from ? from.getRef() : null;
        if (source == null || !source.isValid() || source.equals(player)) return null;
        return middleOf(source, commands, 0.6);
    }

    /** A point this share of the way up someone's body. */
    private static double[] middleOf(Ref<EntityStore> who, CommandBuffer<EntityStore> commands, double share) {
        final TransformComponent transform = commands.getComponent(who, TransformComponent.getComponentType());
        if (transform == null) return null;
        final Vector3d at = transform.getPosition();
        final BoundingBox bounds = commands.getComponent(who, BoundingBox.getComponentType());
        final Box box = bounds != null ? bounds.getBoundingBox() : null;
        return new double[] {at.x, at.y + (box != null ? box.min.y + (box.max.y - box.min.y) * share : 0), at.z};
    }
}
