package dev.hytalevr.plugin;

import com.hypixel.hytale.component.AddReason;
import com.hypixel.hytale.component.CommandBuffer;
import com.hypixel.hytale.component.Holder;
import com.hypixel.hytale.component.Ref;
import com.hypixel.hytale.component.Store;
import com.hypixel.hytale.math.vector.Rotation3f;
import com.hypixel.hytale.math.vector.Transform;
import com.hypixel.hytale.protocol.Direction;
import com.hypixel.hytale.protocol.GameMode;
import com.hypixel.hytale.protocol.InteractionCooldown;
import com.hypixel.hytale.protocol.InteractionType;
import com.hypixel.hytale.protocol.ResetCooldownInteraction;
import com.hypixel.hytale.protocol.SoundCategory;
import com.hypixel.hytale.server.core.asset.type.blocktype.config.BlockType;
import com.hypixel.hytale.server.core.asset.type.item.config.Item;
import com.hypixel.hytale.server.core.asset.type.projectile.config.Projectile;
import com.hypixel.hytale.server.core.entity.InteractionContext;
import com.hypixel.hytale.server.core.entity.InteractionManager;
import com.hypixel.hytale.server.core.entity.UUIDComponent;
import com.hypixel.hytale.server.core.entity.entities.Player;
import com.hypixel.hytale.server.core.entity.entities.ProjectileComponent;
import com.hypixel.hytale.server.core.inventory.InventoryComponent;
import com.hypixel.hytale.server.core.inventory.InventoryUtils;
import com.hypixel.hytale.server.core.inventory.ItemStack;
import com.hypixel.hytale.server.core.inventory.container.CombinedItemContainer;
import com.hypixel.hytale.server.core.modules.entity.component.Intangible;
import com.hypixel.hytale.server.core.modules.entity.component.TransformComponent;
import com.hypixel.hytale.server.core.modules.entity.damage.DeathComponent;
import com.hypixel.hytale.server.core.modules.interaction.InteractionModule;
import com.hypixel.hytale.server.core.modules.interaction.interaction.config.Interaction;
import com.hypixel.hytale.server.core.modules.interaction.interaction.config.RootInteraction;
import com.hypixel.hytale.server.core.modules.interaction.interaction.config.data.Collector;
import com.hypixel.hytale.server.core.modules.interaction.interaction.config.data.CollectorTag;
import com.hypixel.hytale.server.core.modules.interaction.interaction.config.server.LaunchProjectileInteraction;
import com.hypixel.hytale.server.core.modules.interaction.interaction.config.server.ModifyInventoryInteraction;
import com.hypixel.hytale.server.core.modules.physics.util.PhysicsMath;
import com.hypixel.hytale.server.core.modules.projectile.ProjectileModule;
import com.hypixel.hytale.server.core.modules.projectile.component.ImpactModifiers;
import com.hypixel.hytale.server.core.modules.projectile.component.ProjectileLaunchContext;
import com.hypixel.hytale.server.core.modules.projectile.config.ProjectileConfig;
import com.hypixel.hytale.server.core.modules.projectile.event.ProjectileLaunchEvent;
import com.hypixel.hytale.server.core.modules.projectile.interaction.ProjectileInteraction;
import com.hypixel.hytale.server.core.modules.time.TimeResource;
import com.hypixel.hytale.server.core.universe.PlayerRef;
import com.hypixel.hytale.server.core.universe.world.SoundUtil;
import com.hypixel.hytale.server.core.universe.world.World;
import com.hypixel.hytale.server.core.universe.world.storage.EntityStore;
import com.hypixel.hytale.server.core.util.TargetUtil;
import java.lang.reflect.Field;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Deque;
import java.util.List;
import java.util.Map;
import java.util.Optional;
import java.util.WeakHashMap;
import java.util.concurrent.ConcurrentHashMap;
import org.joml.Vector3d;

/**
 * Throws the held item from a VR player's hand. Hytale's own throw waits for a
 * charge or an animation, starts at the eye and always flies as hard, so it
 * can't follow an arm. This starts the very projectile that the item's own
 * attack would, from the hand, as fast as the hand threw it, and takes what the
 * attack would take from the bag. Must run on the player's world thread.
 */
final class Throwing {
    /** Never throws the same item more often than this, seconds. */
    private static final double QUICKEST = 0.2;

    /** What an item's attack throws: one of the two projectile kinds Hytale has, and what goes with it. */
    private record Throw(InteractionType type, String projectile, ProjectileConfig config,
                         List<ModifyInventoryInteraction> takes, int sound, int inARow, double secondsEach) {}

    /** Looked up once per item: it's asked about many times a second. */
    private static final Map<Item, Optional<Throw>> THROWS = Collections.synchronizedMap(new WeakHashMap<>());
    /** By player and item: each has an arm of their own, and worlds run side by side. */
    private static final Map<String, ThrowPace> PACES = new ConcurrentHashMap<>();

    private Throwing() {}

    /** Whether the held item is one to throw by hand. */
    static boolean canThrow(Ref<EntityStore> player, Store<EntityStore> store, Item item, String kind) {
        return HeldKinds.throwsByHand(item.getId(), kind) && find(player, store, item).isPresent();
    }

    private static Optional<Throw> find(Ref<EntityStore> player, Store<EntityStore> store, Item item) {
        Optional<Throw> known = THROWS.get(item);
        if (known == null) {
            try {
                known = Optional.ofNullable(look(player, store, InteractionType.Primary))
                        .or(() -> Optional.ofNullable(look(player, store, InteractionType.Secondary)));
            } catch (RuntimeException | LinkageError e) {
                known = Optional.empty();  // Hytale's own throw still works
            }
            THROWS.put(item, known);
        }
        return known;
    }

    /** The projectile that the held item's attack or use leads to, or null. */
    private static Throw look(Ref<EntityStore> player, Store<EntityStore> store, InteractionType type) {
        final InteractionManager manager =
                store.getComponent(player, InteractionModule.get().getInteractionManagerComponent());
        if (manager == null) return null;
        final InteractionContext context = InteractionContext.forInteraction(manager, player, type, store);
        final String rootId = context.getRootInteractionId(type);
        final RootInteraction root = rootId != null ? RootInteraction.getAssetMap().getAsset(rootId) : null;
        if (root == null) return null;
        final Finder finder = new Finder();
        InteractionManager.walkChain(finder, type, context, root);
        if (finder.projectile == null && finder.config == null) return null;
        final InteractionCooldown cooldown = finder.cooldown != null ? finder.cooldown : root.getCooldown();
        int inARow = 1;
        double each = cooldown != null ? cooldown.cooldown : 0;
        if (cooldown != null && cooldown.chargeTimes != null && cooldown.chargeTimes.length > 0) {
            inARow = cooldown.chargeTimes.length;
            each = Math.max(each, cooldown.chargeTimes[0]);
        }
        return new Throw(type, finder.projectile, finder.config, finder.takes, finder.sound, inARow,
                Math.max(each, QUICKEST));
    }

    /** Walks an attack for the projectile it launches, what it takes from the bag, and its sound. */
    private static final class Finder implements Collector {
        String projectile;
        ProjectileConfig config;
        InteractionCooldown cooldown;
        int sound;
        final List<ModifyInventoryInteraction> takes = new ArrayList<>();
        private final Deque<Integer> sounds = new ArrayDeque<>();

        @Override
        public void start() {}

        @Override
        public void into(InteractionContext context, Interaction interaction) {
            sounds.push(soundOf(interaction));
        }

        @Override
        public boolean collect(CollectorTag tag, InteractionContext context, Interaction interaction) {
            if (interaction instanceof ModifyInventoryInteraction take) {
                takes.add(take);
            } else if (projectile == null && config == null) {
                if (interaction instanceof LaunchProjectileInteraction launch) {
                    if (Projectile.getAssetMap().getAsset(launch.getProjectileId()) != null)
                        projectile = launch.getProjectileId();
                } else if (interaction instanceof ProjectileInteraction launch) {
                    config = launch.getConfig();
                } else if (interaction.toPacket() instanceof ResetCooldownInteraction reset && reset.cooldown != null) {
                    cooldown = reset.cooldown;
                }
                if (projectile != null || config != null) {
                    sound = soundOf(interaction);
                    for (int around : sounds) if (sound == 0) sound = around;
                }
            }
            return false;
        }

        @Override
        public void outof() {
            sounds.pop();
        }

        @Override
        public void finished() {}

        private static int soundOf(Interaction interaction) {
            if (interaction == null || !(interaction.toPacket() instanceof com.hypixel.hytale.protocol.Interaction sent)
                    // A charge's sound is for the charge.
                    || sent instanceof com.hypixel.hytale.protocol.ChargingInteraction || sent.effects == null) return 0;
            return Math.max(sent.effects.worldSoundEventIndex, 0);
        }
    }

    /** Returns "thrown", "wait" (thrown too soon after the last), "none" (nothing to throw) or an error word. */
    static String handle(PlayerRef playerRef, World world, ThrowMessage message) {
        final Ref<EntityStore> player = playerRef.getReference();
        if (player == null || !player.isValid()) return "noplayer";
        final Store<EntityStore> store = world.getEntityStore().getStore();
        final Transform look = TargetUtil.getLook(player, store);
        if (look == null) return "nolook";
        if (store.getComponent(player, DeathComponent.getComponentType()) != null) return "none";
        final Vector3d eye = look.getPosition(), facing = look.getDirection();
        final AxisMapping mapping = SwingHandler.axes(playerRef, message.look(), RayMath.normalize(facing.x, facing.y, facing.z));
        if (mapping == null) return "axes";
        final ItemStack held = SwingHandler.heldItem(player, store);
        final Item item = held != null ? held.getItem() : null;
        if (item == null || !canThrow(player, store, item, SwingHandler.heldKind(held))) return "none";
        final Throw thrown = find(player, store, item).orElseThrow();
        final ThrowPace pace = PACES.computeIfAbsent(playerRef.getUuid() + item.getId(), id -> new ThrowPace());
        if (!pace.take(System.nanoTime() * 1e-9, thrown.inARow, thrown.secondsEach)) return "wait";

        final double[] hand = mapping.apply(message.origin());
        final double[] way = mapping.apply(message.direction());
        // A hand that's inside a wall throws from the eye instead, or it would throw through it.
        if (behindBlock(world, eye, hand)) hand[0] = hand[1] = hand[2] = 0;
        final Vector3d from = new Vector3d(eye.x + hand[0], eye.y + hand[1], eye.z + hand[2]);
        final Vector3d direction = new Vector3d(way[0], way[1], way[2]);

        final boolean[] left = {false};
        // Hytale hands out a command buffer only for a look through the store's chunks: the player's own is enough.
        store.forEachChunk(Player.getComponentType(), (chunk, commands) -> {
            left[0] = launch(player, commands, held, thrown, from, direction, message.power(), message.pointed());
            return true;
        });
        if (!left[0]) pace.giveBack();
        return left[0] ? "thrown" : "none";
    }

    private static boolean launch(Ref<EntityStore> player, CommandBuffer<EntityStore> commands, ItemStack held,
                                  Throw thrown, Vector3d from, Vector3d way, double power, boolean pointed) {
        if (!take(player, commands, held, thrown.takes)) return false;
        final boolean weapon = held.getItem().getWeapon() != null;
        if (thrown.config != null) launchNew(player, commands, thrown, from, way, power, pointed, weapon);
        else launchOld(player, commands, thrown, from, way, power);
        if (thrown.sound != 0) SoundUtil.playSoundEvent3d(thrown.sound, SoundCategory.SFX, from, commands);
        return true;
    }

    /** Spears, darts and rubble. */
    private static void launchOld(Ref<EntityStore> player, CommandBuffer<EntityStore> commands, Throw thrown,
                                  Vector3d from, Vector3d way, double power) {
        final UUIDComponent id = commands.getComponent(player, UUIDComponent.getComponentType());
        if (id == null) return;
        final Rotation3f rotation = facing(way);
        final Holder<EntityStore> holder = ProjectileComponent.assembleDefaultProjectile(
                commands.getResource(TimeResource.getResourceType()), thrown.projectile, from, rotation);
        final ProjectileComponent projectile = holder.getComponent(ProjectileComponent.getComponentType());
        holder.ensureComponent(Intangible.getComponentType());
        if (projectile == null || !projectile.initialize()) return;
        projectile.shoot(holder, id.getUuid(), from.x, from.y, from.z, rotation.yaw(), rotation.pitch());
        // Hytale starts it a block ahead of the eye; your hand is where it is already.
        holder.ensureAndGetComponent(TransformComponent.getComponentType()).setPosition(new Vector3d(from));
        // The physics only takes on what shoot() set at its first tick: asked now, it says 0.
        final double speed = projectile.getProjectile().getMuzzleVelocity() * power;
        projectile.getSimplePhysicsProvider().setVelocity(new Vector3d(way).mul(speed));
        commands.addEntity(holder, AddReason.SPAWN);
    }

    /** Bombs, kunai and the like. */
    private static void launchNew(Ref<EntityStore> player, CommandBuffer<EntityStore> commands, Throw thrown,
                                  Vector3d from, Vector3d way, double power, boolean pointed, boolean weapon) {
        final ProjectileConfig config = thrown.config;
        final Rotation3f rotation = facing(way);
        final Direction lift = config.getSpawnRotationOffset();
        // Hytale turns it up a little, as an arm would, and starts it beside the eye. An arm has done both itself.
        if (!pointed) rotation.add(-lift.pitch, -lift.yaw, 0);
        final Vector3d direction = PhysicsMath.vectorFromAngles(rotation.yaw(), rotation.pitch(), new Vector3d());
        final Vector3d beside = config.getCalculatedOffset(rotation.pitch() + lift.pitch, rotation.yaw() + lift.yaw);
        final Ref<EntityStore> projectile = ProjectileModule.get().spawnProjectile(player, commands, config,
                new Vector3d(from).sub(beside), direction, 1.0f, (float) power);
        final InteractionManager manager =
                commands.getComponent(player, InteractionModule.get().getInteractionManagerComponent());
        final ImpactModifiers modifiers = manager == null ? null : ImpactModifiers.collect(
                InteractionContext.forInteraction(manager, player, thrown.type, commands), player, commands);
        final ProjectileLaunchContext launch = new ProjectileLaunchContext(thrown.type, weapon);
        commands.run(store -> {
            if (!projectile.isValid()) return;
            if (modifiers != null) store.putComponent(projectile, ImpactModifiers.getComponentType(), modifiers);
            store.putComponent(projectile, ProjectileLaunchContext.getComponentType(), launch);
        });
        commands.invoke(player, new ProjectileLaunchEvent(projectile, thrown.type, weapon));
    }

    private static Rotation3f facing(Vector3d way) {
        final Rotation3f rotation = new Rotation3f();
        rotation.setYaw(PhysicsMath.normalizeTurnAngle(PhysicsMath.headingFromDirection(way.x, way.z)));
        rotation.setPitch(PhysicsMath.pitchFromDirection(way.x, way.y, way.z));
        return rotation;
    }

    /** Takes what the attack takes from the bag; false, and nothing taken, when it isn't there. */
    private static boolean take(Ref<EntityStore> player, CommandBuffer<EntityStore> commands, ItemStack held,
                                List<ModifyInventoryInteraction> takes) {
        final Player character = commands.getComponent(player, Player.getComponentType());
        final InventoryComponent.Hotbar hotbar =
                commands.getComponent(player, InventoryComponent.Hotbar.getComponentType());
        if (character == null || hotbar == null) return false;
        for (ModifyInventoryInteraction take : takes) {
            final GameMode only = gameModeOf(take);
            if (only != null && character.getGameMode() != only) continue;
            if (!(take.toPacket() instanceof com.hypixel.hytale.protocol.ModifyInventoryInteraction change)) continue;
            if (change.itemToRemove != null && change.itemToRemove.itemId != null) {
                final CombinedItemContainer bag =
                        InventoryComponent.getCombined(commands, player, InventoryComponent.HOTBAR_STORAGE_BACKPACK);
                final ItemStack taken =
                        new ItemStack(change.itemToRemove.itemId, Math.max(change.itemToRemove.quantity, 1));
                if (!bag.removeItemStack(taken, true, true).succeeded()) return false;
            }
            if (change.adjustHeldItemQuantity < 0) {
                final byte slot = hotbar.getActiveSlot();
                final var taken =
                        hotbar.getInventory().removeItemStackFromSlot(slot, held, -change.adjustHeldItemQuantity);
                if (!taken.succeeded()) return false;
                if (ItemStack.isEmpty(taken.getSlotAfter()))
                    InventoryUtils.refillEmptySlot(player, hotbar.getInventory(), slot, held, commands);
            }
        }
        return true;
    }

    /** The one mode the item is used up in, or null for any. Hytale leaves it out of the packet. */
    private static GameMode gameModeOf(ModifyInventoryInteraction take) {
        try {
            final Field mode = ModifyInventoryInteraction.class.getDeclaredField("requiredGameMode");
            mode.setAccessible(true);
            return (GameMode) mode.get(take);
        } catch (ReflectiveOperationException e) {
            return null;
        }
    }

    private static boolean behindBlock(World world, Vector3d eye, double[] hand) {
        final double[] toHand = RayMath.normalize(hand[0], hand[1], hand[2]);
        if (toHand == null) return false;
        final double distance = Math.sqrt(hand[0] * hand[0] + hand[1] * hand[1] + hand[2] * hand[2]);
        // Grass and flowers don't stop a hand.
        return TargetUtil.getTargetBlock(world.getChunkStore(), (blockId, fluidId) -> isSolid(blockId),
                eye.x, eye.y, eye.z, toHand[0], toHand[1], toHand[2], distance) != null;
    }

    private static boolean isSolid(int blockId) {
        if (blockId == BlockType.EMPTY_ID) return false;
        final BlockType type = BlockType.getAssetMap().getAsset(blockId);
        return type != null && type.getMaterial() == com.hypixel.hytale.protocol.BlockMaterial.Solid;
    }
}
