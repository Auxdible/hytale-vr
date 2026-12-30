package dev.hytalevr.plugin;

import com.hypixel.hytale.component.Ref;
import com.hypixel.hytale.component.Store;
import com.hypixel.hytale.math.shape.Box;
import com.hypixel.hytale.math.vector.Transform;
import com.hypixel.hytale.protocol.BlockMaterial;
import com.hypixel.hytale.protocol.DrawType;
import com.hypixel.hytale.server.core.asset.type.blockhitbox.BlockBoundingBoxes;
import com.hypixel.hytale.server.core.asset.type.blocktype.config.BlockType;
import com.hypixel.hytale.server.core.universe.PlayerRef;
import com.hypixel.hytale.server.core.universe.world.World;
import com.hypixel.hytale.server.core.universe.world.chunk.section.BlockSection;
import com.hypixel.hytale.server.core.universe.world.storage.ChunkStore;
import com.hypixel.hytale.server.core.universe.world.storage.EntityStore;
import com.hypixel.hytale.server.core.util.TargetUtil;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;
import java.util.Map;
import java.util.WeakHashMap;
import java.util.function.Predicate;
import org.joml.Vector3d;

/** Finds the solid blocks around a VR player's head, to fade the view when it goes into one. */
final class HeadCheck {
    /** By player, so that a guest whose look lags behind can't turn anyone else's hands around. */
    private static final Map<PlayerRef, AxisMemory> AXES = Collections.synchronizedMap(new WeakHashMap<>());

    private HeadCheck() {}

    /** How this player's client's axes map to the server's, learned from every look their mod sends. */
    static AxisMemory axes(PlayerRef player) {
        return AXES.computeIfAbsent(player, any -> new AxisMemory());
    }

    /** Must run on the player's world thread. Returns "clear", "near" or "block". */
    static String check(PlayerRef playerRef, World world, HeadMessage message) {
        final Ref<EntityStore> player = playerRef.getReference();
        if (player == null || !player.isValid()) return "clear";
        final Store<EntityStore> store = world.getEntityStore().getStore();
        final Transform look = TargetUtil.getLook(player, store);
        if (look == null) return "clear";
        final Vector3d position = look.getPosition();
        final Vector3d direction = look.getDirection();
        final double[] serverLook = RayMath.normalize(direction.x, direction.y, direction.z);
        if (serverLook == null) return "clear";
        final AxisMapping mapping = axes(playerRef).note(message.look(), serverLook);
        if (mapping == null) return "clear";
        final double[] eye = {position.x, position.y, position.z};
        final double[] offset = mapping.apply(message.offset());
        return switch (HeadSpace.check(eye, offset, solidBoxes(world.getChunkStore(), eye, offset))) {
            case BLOCK -> "block";
            case NEAR -> "near";
            case CLEAR -> "clear";
        };
    }

    /** The hitboxes of the solid blocks around the way from the eye to the head, in world coordinates. */
    private static List<double[]> solidBoxes(ChunkStore chunks, double[] eye, double[] offset) {
        final double[] head = {eye[0] + offset[0], eye[1] + offset[1], eye[2] + offset[2]};
        // Grass, flowers and torches aren't solid.
        return boxes(chunks, eye, head, HeadSpace.NEAR, type -> type.getMaterial() == BlockMaterial.Solid);
    }

    /** The hitboxes of the wanted blocks between two points and this much around them, in world coordinates. */
    static List<double[]> boxes(ChunkStore chunks, double[] a, double[] b, double around, Predicate<BlockType> wanted) {
        final List<double[]> boxes = new ArrayList<>();
        blocks(chunks, a, b, around, (type, turn, x, y, z) -> {
            if (wanted.test(type)) boxes.addAll(boxesOf(type.getHitboxTypeIndex(), turn, x, y, z));
        });
        return boxes;
    }

    /** Gets each block, by its first cell, with its rotation index. */
    interface BlockVisitor {
        void visit(BlockType type, int turn, int x, int y, int z);
    }

    /** Goes over the visible blocks between two points and this much around them. */
    static void blocks(ChunkStore chunks, double[] a, double[] b, double around, BlockVisitor visitor) {
        final int[] from = new int[3];
        final int[] to = new int[3];
        for (int axis = 0; axis < 3; axis++) {
            // One block more each way, for hitboxes that stick out of their own block.
            from[axis] = (int) Math.floor(Math.min(a[axis], b[axis]) - around) - 1;
            to[axis] = (int) Math.floor(Math.max(a[axis], b[axis]) + around) + 1;
        }
        // Sections are 32 blocks a side; only look one up on entering it. Only
        // loaded ones are returned, so this never waits for a chunk.
        for (int sx = from[0] >> 5; sx <= to[0] >> 5; sx++) {
            for (int sy = from[1] >> 5; sy <= to[1] >> 5; sy++) {
                for (int sz = from[2] >> 5; sz <= to[2] >> 5; sz++) {
                    final Ref<ChunkStore> ref = chunks.getChunkSectionReferenceAtBlock(sx << 5, sy << 5, sz << 5);
                    if (ref == null || !ref.isValid()) continue;
                    final BlockSection section = chunks.getStore().getComponent(ref, BlockSection.getComponentType());
                    if (section == null) continue;
                    for (int x = Math.max(from[0], sx << 5); x <= Math.min(to[0], (sx << 5) + 31); x++) {
                        for (int y = Math.max(from[1], sy << 5); y <= Math.min(to[1], (sy << 5) + 31); y++) {
                            for (int z = Math.max(from[2], sz << 5); z <= Math.min(to[2], (sz << 5) + 31); z++) {
                                visitBlock(section, x, y, z, visitor);
                            }
                        }
                    }
                }
            }
        }
    }

    private static void visitBlock(BlockSection section, int x, int y, int z, BlockVisitor visitor) {
        final int lx = x & 31, ly = y & 31, lz = z & 31;
        final int id = section.get(lx, ly, lz);
        if (id == BlockType.EMPTY_ID || id == BlockType.UNKNOWN_ID) return;
        // The extra cells of a block bigger than one: its hitbox belongs to its first cell.
        if (section.getFiller(lx, ly, lz) != 0) return;
        final BlockType type = BlockType.getAssetMap().getAsset(id);
        // An invisible block has no inside to see and nothing to hold.
        if (type == null || type.getDrawType() == DrawType.Empty) return;
        visitor.visit(type, section.getRotationIndex(lx, ly, lz), x, y, z);
    }

    /** A block's boxes of this hitbox type, in world coordinates. */
    static List<double[]> boxesOf(int hitboxType, int turn, int x, int y, int z) {
        final List<double[]> boxes = new ArrayList<>();
        final BlockBoundingBoxes hitbox = BlockBoundingBoxes.getAssetMap().getAsset(hitboxType);
        final BlockBoundingBoxes.RotatedVariantBoxes turned = hitbox != null ? hitbox.get(turn) : null;
        if (turned == null) return boxes;
        // Stairs and the like are several boxes; the rest are just the one around them.
        final Box[] parts = turned.hasDetailBoxes() ? turned.getDetailBoxes() : new Box[] {turned.getBoundingBox()};
        for (Box box : parts) {
            if (box == null) continue;
            boxes.add(new double[] {x + box.min.x, y + box.min.y, z + box.min.z,
                    x + box.max.x, y + box.max.y, z + box.max.z});
        }
        return boxes;
    }
}
