package dev.hytalevr.plugin;

import com.hypixel.hytale.component.Ref;
import com.hypixel.hytale.component.Store;
import com.hypixel.hytale.math.util.ChunkUtil;
import com.hypixel.hytale.math.vector.Rotation3f;
import com.hypixel.hytale.math.vector.Transform;
import com.hypixel.hytale.protocol.BlockMaterial;
import com.hypixel.hytale.protocol.MovementStates;
import com.hypixel.hytale.server.core.asset.type.blocktype.config.BlockType;
import com.hypixel.hytale.server.core.asset.type.fluid.Fluid;
import com.hypixel.hytale.server.core.entity.movement.MovementStatesComponent;
import com.hypixel.hytale.server.core.modules.entity.component.HeadRotation;
import com.hypixel.hytale.server.core.modules.entity.component.TransformComponent;
import com.hypixel.hytale.server.core.modules.entity.damage.DeathComponent;
import com.hypixel.hytale.server.core.modules.entity.teleport.Teleport;
import com.hypixel.hytale.server.core.universe.PlayerRef;
import com.hypixel.hytale.server.core.universe.world.World;
import com.hypixel.hytale.server.core.universe.world.chunk.section.BlockSection;
import com.hypixel.hytale.server.core.universe.world.chunk.section.FluidSection;
import com.hypixel.hytale.server.core.universe.world.storage.ChunkStore;
import com.hypixel.hytale.server.core.universe.world.storage.EntityStore;
import com.hypixel.hytale.server.core.util.TargetUtil;
import java.util.Locale;
import org.joml.Vector3d;

/**
 * Teleport movement: works out where the arc from the hand lands and moves
 * the player there. The client only says where its hand is, never where to go.
 */
final class TeleportHandler {
    /** Time between jumps. */
    static final long COOLDOWN_NANOS = 400_000_000L;

    private static long lastJump = System.nanoTime() - COOLDOWN_NANOS;
    /** The client's axes, from the last time your look told them apart (see AxisMapping.findClear). */
    private static AxisMapping axes;

    private TeleportHandler() {}

    /**
     * Must run on the player's world thread. For an arc: "ok time x y z" with
     * where the feet would go from the eye in the client's axes, "no time", or
     * "walk" when the stick should walk as usual. For a jump: "ok" or "no why".
     */
    static String handle(PlayerRef playerRef, World world, TeleportMessage message) {
        final boolean jump = message.jump();
        final Ref<EntityStore> player = playerRef.getReference();
        if (player == null || !player.isValid()) return jump ? "no player" : "walk";
        final Store<EntityStore> store = world.getEntityStore().getStore();
        if (store.getComponent(player, DeathComponent.getComponentType()) != null) return jump ? "no dead" : "no 0";
        final MovementStatesComponent movement = store.getComponent(player, MovementStatesComponent.getComponentType());
        final MovementStates states = movement != null ? movement.getMovementStates() : null;
        // Swimming, climbing and flying have no floor to jump from, and riding steers.
        final String doing = SwingHandler.heldState(player, store);
        if (states == null || states.inFluid || states.swimming || states.climbing || states.flying
                || doing.contains("+mounted") || doing.contains("+gliding")) {
            return jump ? "no footing" : "walk";
        }
        // Only from the ground: a hop would add to the climb, and a fall would lose its landing.
        if (!states.onGround) return jump ? "no ground" : "no 0";

        final TransformComponent transform = store.getComponent(player, TransformComponent.getComponentType());
        final Transform look = TargetUtil.getLook(player, store);
        if (transform == null || look == null) return jump ? "no look" : "no 0";
        final Vector3d at = transform.getPosition();
        final Vector3d eyeAt = look.getPosition();
        final Vector3d way = look.getDirection();
        final double[] serverLook = RayMath.normalize(way.x, way.y, way.z);
        if (serverLook == null) return jump ? "no look" : "no 0";
        final AxisMapping clear = AxisMapping.findClear(message.ray().look(), serverLook);
        if (clear != null) axes = clear;
        final AxisMapping mapping = axes != null ? axes : AxisMapping.find(message.ray().look(), serverLook);
        if (mapping == null) return jump ? "no axes" : "no 0";

        final double[] feet = {at.x, at.y, at.z};
        final double[] eye = {eyeAt.x, eyeAt.y, eyeAt.z};
        final double[] offset = mapping.apply(message.ray().origin());
        final double[] hand = {eye[0] + offset[0], eye[1] + offset[1], eye[2] + offset[2]};
        final ArcMath.Result arc = ArcMath.trace(feet, eye, hand, mapping.apply(message.ray().direction()),
                blocks(world));
        if (!jump) {
            if (!arc.ok()) return String.format(Locale.ROOT, "no %.3f", arc.time());
            final double[] landing = mapping.apply(  // the mapping is its own inverse
                    new double[] {arc.x() - eye[0], arc.y() - eye[1], arc.z() - eye[2]});
            return String.format(Locale.ROOT, "ok %.3f %.4f %.4f %.4f", arc.time(), landing[0], landing[1], landing[2]);
        }
        if (!arc.ok()) return "no landing";
        final long now = System.nanoTime();
        if (now - lastJump < COOLDOWN_NANOS) return "no cooldown";
        // Hytale is still busy with an earlier teleport.
        if (store.getComponent(player, Teleport.getComponentType()) != null) return "no busy";
        // Body and head keep the exact turn they have: the VR mod steers
        // Hytale's camera with mouse motion and would fight any change.
        final Rotation3f body = new Rotation3f(transform.getRotation());
        final HeadRotation head = store.getComponent(player, HeadRotation.getComponentType());
        final Rotation3f headTurn = new Rotation3f(head != null ? head.getRotation() : body);
        store.addComponent(player, Teleport.getComponentType(),
                Teleport.createExact(new Vector3d(arc.x(), arc.y(), arc.z()), body, headTurn));
        lastJump = now;
        return "ok";
    }

    /** What's in each block of the world. Blocks that aren't loaded are never waited for. */
    private static ArcMath.Blocks blocks(World world) {
        final ChunkStore chunks = world.getChunkStore();
        final Store<ChunkStore> store = chunks.getStore();
        return (x, y, z) -> {
            final Ref<ChunkStore> section = chunks.getChunkSectionReferenceAtBlock(x, y, z);
            if (section == null || !section.isValid()) return ArcMath.Cell.UNKNOWN;
            final BlockSection blockSection = store.getComponent(section, BlockSection.getComponentType());
            if (blockSection == null) return ArcMath.Cell.UNKNOWN;
            final int localX = x & ChunkUtil.SIZE_MASK, localY = y & ChunkUtil.SIZE_MASK, localZ = z & ChunkUtil.SIZE_MASK;
            final int id = blockSection.get(localX, localY, localZ);
            if (id != BlockType.EMPTY_ID) {
                final BlockType type = BlockType.getAssetMap().getAsset(id);
                if (type == null || type.isUnknown()) return ArcMath.Cell.UNKNOWN;
                if (type.getMaterial() == BlockMaterial.Solid) return ArcMath.Cell.SOLID;
            }
            final FluidSection fluids = store.getComponent(section, FluidSection.getComponentType());
            return fluids != null && fluids.getFluidId(localX, localY, localZ) != Fluid.EMPTY_ID
                    ? ArcMath.Cell.FLUID : ArcMath.Cell.OPEN;
        };
    }
}
