package dev.hytalevr.plugin;

import com.hypixel.hytale.builtin.mounts.MountedComponent;
import com.hypixel.hytale.component.Ref;
import com.hypixel.hytale.component.Store;
import com.hypixel.hytale.math.shape.Box;
import com.hypixel.hytale.math.vector.Transform;
import com.hypixel.hytale.protocol.GameMode;
import com.hypixel.hytale.protocol.MovementStates;
import com.hypixel.hytale.server.core.asset.type.blocktype.config.BlockType;
import com.hypixel.hytale.server.core.asset.type.item.config.Item;
import com.hypixel.hytale.server.core.asset.type.item.config.ItemTool;
import com.hypixel.hytale.server.core.entity.entities.Player;
import com.hypixel.hytale.server.core.entity.movement.MovementStatesComponent;
import com.hypixel.hytale.server.core.inventory.InventoryComponent;
import com.hypixel.hytale.server.core.inventory.ItemStack;
import com.hypixel.hytale.server.core.modules.entity.component.BoundingBox;
import com.hypixel.hytale.server.core.modules.entity.component.TransformComponent;
import com.hypixel.hytale.server.core.modules.entity.damage.Damage;
import com.hypixel.hytale.server.core.modules.entity.damage.DamageCause;
import com.hypixel.hytale.server.core.modules.entity.damage.DamageSystems;
import com.hypixel.hytale.server.core.modules.entitystats.EntityStatMap;
import com.hypixel.hytale.server.core.modules.entitystats.EntityStatValue;
import com.hypixel.hytale.server.core.modules.entitystats.asset.DefaultEntityStatTypes;
import com.hypixel.hytale.server.core.modules.interaction.BlockHarvestUtils;
import com.hypixel.hytale.server.core.modules.time.WorldTimeResource;
import com.hypixel.hytale.server.core.universe.PlayerRef;
import com.hypixel.hytale.server.core.universe.world.World;
import com.hypixel.hytale.server.core.universe.world.storage.ChunkStore;
import com.hypixel.hytale.server.core.universe.world.storage.EntityStore;
import com.hypixel.hytale.server.core.util.TargetUtil;
import java.time.LocalDateTime;
import java.util.List;
import org.joml.Vector3d;
import org.joml.Vector3i;

/**
 * Resolves a VR swing on the world thread: finds the first mob or block along
 * the hand's ray and hits it the way a click would, with the held item.
 */
final class SwingHandler {
    /** How far a swing reaches from the hand, in blocks. */
    static final double REACH = 4.5;
    /** A mob this close to the hand is hit whichever way the hand points: the blade sweeps through it. */
    static final double MELEE = 1.6;

    private SwingHandler() {}

    /**
     * The client's axes as they're known from every look so far, or a guess
     * from this one. A wrong guess (looking straight down or along an axis)
     * would mirror the target and turn the client's camera away from it.
     */
    static AxisMapping axes(PlayerRef player, double[] clientLook, double[] serverLook) {
        if (serverLook == null) return null;
        final AxisMapping known = HeadCheck.axes(player).note(clientLook, serverLook);
        return known != null ? known : AxisMapping.find(clientLook, serverLook);
    }

    /** Must run on the player's world thread. Returns "block", "entity", "none" or an error word. */
    static String handle(PlayerRef playerRef, World world, SwingMessage swing) {
        final Ref<EntityStore> player = playerRef.getReference();
        if (player == null || !player.isValid()) return "noplayer";
        final Store<EntityStore> store = world.getEntityStore().getStore();

        final Transform look = TargetUtil.getLook(player, store);
        if (look == null) return "nolook";
        final Vector3d eye = look.getPosition();
        final Vector3d serverLookVector = look.getDirection();
        final double[] serverLook = RayMath.normalize(serverLookVector.x, serverLookVector.y, serverLookVector.z);
        if (serverLook == null) return "nolook";
        final AxisMapping mapping = axes(playerRef, swing.look(), serverLook);
        if (mapping == null) return "axes";

        final double[] offset = mapping.apply(swing.origin());
        final double[] direction = mapping.apply(swing.direction());
        final double ox = eye.x + offset[0];
        final double oy = eye.y + offset[1];
        final double oz = eye.z + offset[2];

        // An empty hand punches, whatever the other one holds.
        final ItemStack held = swing.fist() ? null : heldItem(player, store);
        final Item heldItem = held != null ? held.getItem() : null;
        // Where the blade went: the mob it passed through, when the client
        // sent the swing's path.
        final Swept swept = swing.fromOrigin() != null
                ? sweep(player, store, eye, mapping, swing, offset, direction) : null;
        // Weapons go through Hytale's own attack (its damage, knockback and
        // combos), which a plugin can't replay: the client clicks instead,
        // with its camera turned to the mob the blade passed through.
        if (heldItem != null && heldItem.getWeapon() != null) {
            if (swept == null) return "click";
            final double[] toTarget = RayMath.normalize(swept.center()[0] - eye.x, swept.center()[1] - eye.y,
                    swept.center()[2] - eye.z);
            if (toTarget == null) return "click";
            final double[] way = mapping.apply(toTarget);  // the mapping is its own inverse
            return String.format(java.util.Locale.ROOT, "click %.5f %.5f %.5f", way[0], way[1], way[2]);
        }
        if (swept != null) {
            hitEntity(player, swept.target(), held, store);
            return "entity";
        }

        // Mobs and other players: the nearest bounding box the ray enters.
        Ref<EntityStore> entityHit = null;
        double entityDistance = Double.POSITIVE_INFINITY;
        final Vector3d middle = new Vector3d(
                ox + direction[0] * REACH * 0.5, oy + direction[1] * REACH * 0.5, oz + direction[2] * REACH * 0.5);
        final List<Ref<EntityStore>> nearby = TargetUtil.getAllEntitiesInSphere(middle, REACH * 0.5 + 2.0, store);
        for (Ref<EntityStore> candidate : nearby) {
            if (candidate == null || !candidate.isValid() || candidate.getIndex() == player.getIndex()) continue;
            final TransformComponent transform = store.getComponent(candidate, TransformComponent.getComponentType());
            final BoundingBox bounds = store.getComponent(candidate, BoundingBox.getComponentType());
            if (transform == null || bounds == null) continue;
            final Vector3d position = transform.getPosition();
            final Box box = bounds.getBoundingBox();
            final double minX = position.x + box.min.x, minY = position.y + box.min.y, minZ = position.z + box.min.z;
            final double maxX = position.x + box.max.x, maxY = position.y + box.max.y, maxZ = position.z + box.max.z;
            double t = RayMath.rayBoxEntry(ox, oy, oz, direction[0], direction[1], direction[2],
                    minX, minY, minZ, maxX, maxY, maxZ);
            final double dx = Math.max(Math.max(minX - ox, 0), ox - maxX);
            final double dy = Math.max(Math.max(minY - oy, 0), oy - maxY);
            final double dz = Math.max(Math.max(minZ - oz, 0), oz - maxZ);
            final double near = Math.sqrt(dx * dx + dy * dy + dz * dz);
            if (near <= MELEE && (Double.isNaN(t) || near < t)) t = near;
            if (!Double.isNaN(t) && t <= REACH && t < entityDistance) {
                entityDistance = t;
                entityHit = candidate;
            }
        }

        // Blocks: Hytale's own ray march, stopping at the first non-empty block.
        final ChunkStore chunks = world.getChunkStore();
        final Vector3i blockHit = TargetUtil.getTargetBlock(chunks,
                (blockId, fluidId) -> blockId != BlockType.EMPTY_ID,
                ox, oy, oz, direction[0], direction[1], direction[2], REACH);
        double blockDistance = Double.POSITIVE_INFINITY;
        if (blockHit != null) {
            final double t = RayMath.rayBoxEntry(ox, oy, oz, direction[0], direction[1], direction[2],
                    blockHit.x, blockHit.y, blockHit.z, blockHit.x + 1, blockHit.y + 1, blockHit.z + 1);
            blockDistance = Double.isNaN(t) ? REACH : t;
        }

        if (entityHit != null && entityDistance <= blockDistance) {
            hitEntity(player, entityHit, held, store);
            return "entity";
        }
        if (entityHit != null && entityDistance <= MELEE) {
            hitEntity(player, entityHit, held, store);
            return "entity";
        }
        if (blockHit != null) {
            return hitBlock(player, blockHit, held, chunks, store) ? "block" : "blocked";
        }
        return "none";
    }

    /** How far a blade reaches past the hand when the client doesn't say, in blocks. */
    static final double DEFAULT_BLADE = 1.2;
    /** Slack around a mob's box for a blade passing close by, in blocks. */
    static final double BLADE_MARGIN = 0.15;

    /** A mob a swing's blade passed through, and the middle of its box. */
    private record Swept(Ref<EntityStore> target, double[] center) {}

    /**
     * The mob the blade passed through the most on its way from where the
     * hand was to where it is, or null. offset and direction are the swing's
     * end, already in the server's axes.
     */
    private static Swept sweep(Ref<EntityStore> player, Store<EntityStore> store, Vector3d eye, AxisMapping mapping,
                               SwingMessage swing, double[] offset, double[] direction) {
        final double reach = swing.reach() > 0.1 ? swing.reach() : DEFAULT_BLADE;
        final double[] fromOffset = mapping.apply(swing.fromOrigin());
        final double[] fromDirection = mapping.apply(swing.fromDirection());
        final double[] from = {eye.x + fromOffset[0], eye.y + fromOffset[1], eye.z + fromOffset[2]};
        final double[] to = {eye.x + offset[0], eye.y + offset[1], eye.z + offset[2]};
        final Vector3d middle = new Vector3d((from[0] + to[0]) * 0.5, (from[1] + to[1]) * 0.5, (from[2] + to[2]) * 0.5);
        Swept best = null;
        double bestShare = 0;
        double bestDistance = Double.POSITIVE_INFINITY;
        for (Ref<EntityStore> candidate : TargetUtil.getAllEntitiesInSphere(middle, reach + 3.0, store)) {
            if (candidate == null || !candidate.isValid() || candidate.getIndex() == player.getIndex()) continue;
            final TransformComponent transform = store.getComponent(candidate, TransformComponent.getComponentType());
            final BoundingBox bounds = store.getComponent(candidate, BoundingBox.getComponentType());
            if (transform == null || bounds == null) continue;
            final Vector3d position = transform.getPosition();
            final Box box = bounds.getBoundingBox();
            final double minX = position.x + box.min.x, minY = position.y + box.min.y, minZ = position.z + box.min.z;
            final double maxX = position.x + box.max.x, maxY = position.y + box.max.y, maxZ = position.z + box.max.z;
            final double share = RayMath.sweepThroughBox(from, fromDirection, to, direction, reach, BLADE_MARGIN,
                    minX, minY, minZ, maxX, maxY, maxZ);
            if (share <= 0) continue;
            final double[] center = {(minX + maxX) * 0.5, (minY + maxY) * 0.5, (minZ + maxZ) * 0.5};
            final double dx = center[0] - to[0], dy = center[1] - to[1], dz = center[2] - to[2];
            final double distance = Math.sqrt(dx * dx + dy * dy + dz * dz);
            // The one the blade spent longest in; the nearest when it's close.
            if (share > bestShare * 1.5 || (share * 1.5 >= bestShare && distance < bestDistance)) {
                best = new Swept(candidate, center);
                bestShare = Math.max(share, bestShare);
                bestDistance = distance;
            }
        }
        return best;
    }

    /** How far Hytale's own interactions reach along the look, in blocks. */
    static final double AIM_REACH = 5.0;
    /** How far ahead a drawn bow's line is traced, in blocks. */
    static final double BOW_REACH = 64.0;

    /**
     * What the hand's ray reaches and what's held: "distance kind [x y z]",
     * where the distance is to the first mob or block in reach (or "none"),
     * the kind is one of HeldKinds' kinds with any of heldState's flags, and x y z is
     * the way to look from the eye to hit it. Must run on the player's world thread.
     */
    static String aim(PlayerRef playerRef, World world, AimMessage aim) {
        final Ref<EntityStore> player = playerRef.getReference();
        if (player == null || !player.isValid()) return "none none";
        final Store<EntityStore> store = world.getEntityStore().getStore();
        final String kind = heldState(player, store);
        final Transform look = TargetUtil.getLook(player, store);
        if (look == null) return "none " + kind;
        final Vector3d eye = look.getPosition();
        final Vector3d serverLookVector = look.getDirection();
        final double[] serverLook = RayMath.normalize(serverLookVector.x, serverLookVector.y, serverLookVector.z);
        if (serverLook == null) return "none " + kind;
        final AxisMapping mapping = axes(playerRef, aim.look(), serverLook);
        if (mapping == null) return "none " + kind;
        final double[] offset = mapping.apply(aim.origin());
        final double[] direction = mapping.apply(aim.direction());
        final double ox = eye.x + offset[0], oy = eye.y + offset[1], oz = eye.z + offset[2];
        // A bow reaches much further than a hand.
        final String held = kind.split("\\+", 2)[0];
        if (held.equals("gun")) noteBarrel(playerRef, world, eye, offset, direction);
        else MuzzleShots.lower(playerRef.getUuid());
        final boolean ranged = held.equals("bow") || held.equals("crossbow") || held.equals("gun")
                || held.equals("throw") || held.equals("spear") || held.equals("staff");
        final double reach = ranged ? BOW_REACH : AIM_REACH;
        double best = Double.POSITIVE_INFINITY;
        double inside = Double.NaN;  // a point inside what's hit, along the ray

        final Vector3d middle = new Vector3d(ox + direction[0] * reach * 0.5,
                oy + direction[1] * reach * 0.5, oz + direction[2] * reach * 0.5);
        for (Ref<EntityStore> candidate : TargetUtil.getAllEntitiesInSphere(middle, reach * 0.5 + 2.0, store)) {
            if (candidate == null || !candidate.isValid() || candidate.getIndex() == player.getIndex()) continue;
            final TransformComponent transform = store.getComponent(candidate, TransformComponent.getComponentType());
            final BoundingBox bounds = store.getComponent(candidate, BoundingBox.getComponentType());
            if (transform == null || bounds == null) continue;
            final Vector3d position = transform.getPosition();
            final Box box = bounds.getBoundingBox();
            final double[] lo = {position.x + box.min.x, position.y + box.min.y, position.z + box.min.z};
            final double[] hi = {position.x + box.max.x, position.y + box.max.y, position.z + box.max.z};
            final double t = RayMath.rayBoxEntry(ox, oy, oz, direction[0], direction[1], direction[2],
                    lo[0], lo[1], lo[2], hi[0], hi[1], hi[2]);
            if (!Double.isNaN(t) && t <= reach && t < best) {
                best = t;
                inside = middleOf(t, RayMath.rayBoxExit(ox, oy, oz, direction[0], direction[1], direction[2],
                        lo[0], lo[1], lo[2], hi[0], hi[1], hi[2]));
            }
        }

        final Vector3i block = TargetUtil.getTargetBlock(world.getChunkStore(),
                (blockId, fluidId) -> blockId != BlockType.EMPTY_ID,
                ox, oy, oz, direction[0], direction[1], direction[2], reach);
        if (block != null) {
            final double t = RayMath.rayBoxEntry(ox, oy, oz, direction[0], direction[1], direction[2],
                    block.x, block.y, block.z, block.x + 1, block.y + 1, block.z + 1);
            if (!Double.isNaN(t) && t < best) {
                best = t;
                inside = middleOf(t, RayMath.rayBoxExit(ox, oy, oz, direction[0], direction[1], direction[2],
                        block.x, block.y, block.z, block.x + 1, block.y + 1, block.z + 1));
            }
        }
        if (!Double.isFinite(best)) return "none " + kind;
        final String distance = String.format(java.util.Locale.ROOT, "%.3f", best);
        // Hytale acts along its camera, from your eye: the way from the eye to
        // the middle of what the hand's ray hits, in the client's axes, so the
        // camera turns to exactly that block or mob (a point on its surface
        // could graze past it to the next one).
        final double[] toTarget = RayMath.normalize(ox + direction[0] * inside - eye.x,
                oy + direction[1] * inside - eye.y, oz + direction[2] * inside - eye.z);
        if (toTarget == null) return distance + " " + kind;
        final double[] way = mapping.apply(toTarget);  // the mapping is its own inverse
        return String.format(java.util.Locale.ROOT, "%s %s %.5f %.5f %.5f", distance, kind, way[0], way[1], way[2]);
    }

    /** Remembers where the gun's barrel is for its bullets, unless a wall is between it and the player. */
    private static void noteBarrel(PlayerRef playerRef, World world, Vector3d eye, double[] fromEye, double[] way) {
        // Up to where the furthest bullet starts.
        final double x = fromEye[0] + way[0], y = fromEye[1] + way[1], z = fromEye[2] + way[2];
        final double[] toFront = RayMath.normalize(x, y, z);
        if (toFront == null || TargetUtil.getTargetBlock(world.getChunkStore(),
                (blockId, fluidId) -> blockId != BlockType.EMPTY_ID, eye.x, eye.y, eye.z,
                toFront[0], toFront[1], toFront[2], Math.sqrt(x * x + y * y + z * z)) != null) {
            MuzzleShots.lower(playerRef.getUuid());
            return;
        }
        MuzzleShots.point(playerRef.getUuid(), fromEye, way);
    }

    /** Halfway through what the ray hits, but no deeper than half a block. */
    private static double middleOf(double entry, double exit) {
        if (Double.isNaN(exit) || exit <= entry) return entry + 0.05;
        return Math.min((entry + exit) * 0.5, entry + 0.5);
    }

    /** What the VR mod needs to know about the held item to handle it (see HeldKinds). */
    static String heldKind(ItemStack held) {
        final Item item = held != null ? held.getItem() : null;
        if (item == null) return "none";
        return HeldKinds.kindOf(item.getId(), item.getPlayerAnimationsId(), item.getWeapon() != null,
                item.getTool() != null, item.isConsumable(), item.hasBlockType());
    }

    /** Whether Hytale shows the off hand's item beside this one: a bow or a pickaxe takes both hands. */
    static boolean leavesOffHandFree(ItemStack held) {
        if (ItemStack.isEmpty(held)) return true;
        final Item item = held.getItem();
        return item == null || item.getUtility() == null || item.getUtility().isCompatible();
    }

    /**
     * The held kind with what the player is doing: "+mounted" while riding a
     * boat, mount or seat (the stick steers it), "+gliding" with a glider
     * open, "+shield" with a shield out in the utility (off-hand) slot, and
     * "+crouching" and "+creative", in which Hytale places food instead of
     * eating it. A crossbow with room for more arrows adds "+reload", and
     * "+empty" with none loaded. What can be thrown by hand (see Throwing)
     * adds "+throws". Bows, crossbows and guns say how many shots
     * are left (see HeldKinds.ammoFlag). Last comes the player's health (see
     * HeldKinds.healthFlag).
     */
    static String heldState(Ref<EntityStore> player, Store<EntityStore> store) {
        final ItemStack held = heldItem(player, store);
        final String kind = heldKind(held);
        final StringBuilder state = new StringBuilder(kind);
        try {
            final MountedComponent mounted = store.getComponent(player, MountedComponent.getComponentType());
            if (mounted != null) state.append("+mounted");
            if (BoatOars.boatOf(mounted, store) != null) state.append(mounted.isPassenger() ? "+passenger" : "+boat");
        } catch (RuntimeException | LinkageError e) {
            // Mounts are a built-in module that may not be loaded.
        }
        final MovementStatesComponent movement =
                store.getComponent(player, MovementStatesComponent.getComponentType());
        if (movement != null && movement.getMovementStates() != null) {
            final MovementStates states = movement.getMovementStates();
            if (states.gliding) state.append("+gliding");
            if (states.crouching) state.append("+crouching");
            if ((states.mounting || states.passenger) && state.indexOf("+mounted") < 0) state.append("+mounted");
        }
        final Player character = store.getComponent(player, Player.getComponentType());
        final boolean creative = character != null && character.getGameMode() == GameMode.Creative;
        if (creative) state.append("+creative");
        final InventoryComponent.Utility utility =
                store.getComponent(player, InventoryComponent.Utility.getComponentType());
        if (utility != null) {
            final ItemStack offhand = utility.getActiveItem();
            if (!ItemStack.isEmpty(offhand) && leavesOffHandFree(heldItem(player, store))
                    && "shield".equals(heldKind(offhand))) state.append("+shield");
        }
        if (state.indexOf("crossbow") == 0) {
            final EntityStatMap stats = store.getComponent(player, EntityStatMap.getComponentType());
            final EntityStatValue ammo = stats != null ? stats.get(DefaultEntityStatTypes.getAmmo()) : null;
            if (ammo != null && ammo.get() < ammo.getMax()) {
                state.append("+reload");
                if (ammo.get() < 1) state.append("+empty");
            }
        }
        if (held != null && Throwing.canThrow(player, store, held.getItem(), kind)) state.append("+throws");
        if (kind.equals("crossbow") || kind.equals("gun") || kind.equals("bow"))
            state.append(Ammo.flag(player, store, held.getItem(), kind, creative));
        try {
            final EntityStatMap stats = store.getComponent(player, EntityStatMap.getComponentType());
            final EntityStatValue health = stats != null ? stats.get(DefaultEntityStatTypes.getHealth()) : null;
            if (health != null) state.append(HeldKinds.healthFlag(health.get(), health.getMax()));
            final EntityStatValue stamina = stats != null ? stats.get(DefaultEntityStatTypes.getStamina()) : null;
            if (stamina != null) state.append(HeldKinds.staminaFlag(stamina.get(), stamina.getMax()));
            final EntityStatValue mana = stats != null ? stats.get(DefaultEntityStatTypes.getMana()) : null;
            if (mana != null) state.append(HeldKinds.manaFlag(mana.get(), mana.getMax()));
        } catch (RuntimeException | LinkageError e) {
            // Only the damage buzz and the wrist display need it, so the rest still goes out without.
        }
        try {
            final WorldTimeResource time = store.getResource(WorldTimeResource.getResourceType());
            final LocalDateTime now = time != null ? time.getGameDateTime() : null;
            if (now != null) state.append(HeldKinds.timeFlag(now.getHour(), now.getMinute()));
        } catch (RuntimeException | LinkageError e) {
            // Likewise.
        }
        return state.toString();
    }

    static ItemStack heldItem(Ref<EntityStore> player, Store<EntityStore> store) {
        final InventoryComponent.Hotbar hotbar = store.getComponent(player, InventoryComponent.Hotbar.getComponentType());
        if (hotbar == null) return null;
        final ItemStack stack = hotbar.getActiveItem();
        return ItemStack.isEmpty(stack) ? null : stack;
    }

    private static boolean hitBlock(Ref<EntityStore> player, Vector3i target, ItemStack held,
                                    ChunkStore chunks, Store<EntityStore> store) {
        final Ref<ChunkStore> section = chunks.getChunkSectionReferenceAtBlock(target.x, target.y, target.z);
        if (section == null || !section.isValid()) return false;
        final Item item = held != null ? held.getItem() : null;
        final ItemTool tool = item != null ? item.getTool() : null;
        // Same arguments Hytale's own BreakBlock interaction uses for one hit.
        return BlockHarvestUtils.performBlockDamage(player, player, target, held, tool, null, false,
                1.0f, 0, false, section, store, chunks.getStore());
    }

    private static void hitEntity(Ref<EntityStore> player, Ref<EntityStore> target, ItemStack held,
                                  Store<EntityStore> store) {
        final int cause = DamageCause.getAssetMap().getIndex("Physical");
        if (cause < 0) return;
        final Damage damage = new Damage(new Damage.EntitySource(player), cause, swingDamage(held));
        DamageSystems.executeDamage(target, store, damage);
    }

    /**
     * Hytale computes weapon damage inside its attack interactions, which a
     * plugin cannot replay for an arbitrary target. Until it can, a swing deals
     * a flat amount by what is held.
     */
    private static float swingDamage(ItemStack held) {
        final Item item = held != null ? held.getItem() : null;
        if (item == null) return 1.0f;
        if (item.getWeapon() != null) return 5.0f;
        if (item.getTool() != null) return 3.0f;
        return 1.0f;
    }
}
