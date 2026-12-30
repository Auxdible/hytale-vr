package dev.hytalevr.plugin;

import com.hypixel.hytale.component.Ref;
import com.hypixel.hytale.component.Store;
import com.hypixel.hytale.math.vector.Transform;
import com.hypixel.hytale.protocol.InteractionType;
import com.hypixel.hytale.server.core.asset.type.blocktype.config.BlockType;
import com.hypixel.hytale.server.core.universe.PlayerRef;
import com.hypixel.hytale.server.core.universe.world.World;
import com.hypixel.hytale.server.core.universe.world.storage.EntityStore;
import com.hypixel.hytale.server.core.util.TargetUtil;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import org.joml.Vector3d;

/**
 * Finds the door, chest, lever or plant each hand is at. The mod then turns
 * Hytale's camera to it and presses Hytale's own interact key, so the game's
 * rules, sounds and screens stay as they are.
 */
final class HandUse {
    /** Big doors reach this far from their first cell, which is where a block is found. */
    private static final double AROUND = 2;

    private HandUse() {}

    /**
     * Must run on the player's world thread. Returns "hands" and two times "x y z":
     * the hands at something they can use (1 left + 2 right), and for the left
     * and the right the way to look from the eye to use it, in the client's axes.
     */
    static String handle(PlayerRef playerRef, World world, UseMessage message) {
        final String nothing = "0 0 0 0 0 0 0";
        final Ref<EntityStore> player = playerRef.getReference();
        if (player == null || !player.isValid()) return nothing;
        final Store<EntityStore> store = world.getEntityStore().getStore();
        final Transform look = TargetUtil.getLook(player, store);
        if (look == null) return nothing;
        final Vector3d at = look.getPosition(), way = look.getDirection();
        final double[] serverLook = RayMath.normalize(way.x, way.y, way.z);
        final AxisMapping axes = serverLook != null ? HeadCheck.axes(playerRef).note(message.look(), serverLook) : null;
        if (axes == null) return nothing;
        final double[] eye = {at.x, at.y, at.z};
        int hands = 0;
        final StringBuilder ways = new StringBuilder();
        for (int hand = 1; hand <= 2; hand++) {
            final double[] offset = axes.apply(hand == 1 ? message.left() : message.right());
            final double[] palm = {eye[0] + offset[0], eye[1] + offset[1], eye[2] + offset[2]};
            double[] to = (message.hands() & hand) != 0 ? wayTo(world, eye, palm) : null;
            if (to != null) {
                hands |= hand;
                to = axes.apply(to);  // the mapping is its own inverse
            } else {
                to = new double[3];
            }
            ways.append(String.format(Locale.ROOT, " %.5f %.5f %.5f", to[0], to[1], to[2]));
        }
        return hands + ways.toString();
    }

    /** The nearest block so far that a hand could use. */
    private static final class Near {
        double apart = UseMath.TOUCH;
        List<double[]> boxes;
        int x, y, z;
    }

    private static double[] wayTo(World world, double[] eye, double[] palm) {
        final Near near = new Near();
        HeadCheck.blocks(world.getChunkStore(), palm, palm, AROUND, (type, turn, x, y, z) -> {
            if (!grabbed(type)) return;
            final List<double[]> boxes = target(type, turn, x, y, z);
            final double apart = ClimbMath.nearest(palm, boxes);
            if (apart > near.apart) return;
            near.apart = apart;
            near.boxes = boxes;
            near.x = x;
            near.y = y;
            near.z = z;
        });
        if (near.boxes == null) return null;
        final List<double[]> others = new ArrayList<>();
        HeadCheck.blocks(world.getChunkStore(), eye, palm, AROUND, (type, turn, x, y, z) -> {
            if (x != near.x || y != near.y || z != near.z) others.addAll(target(type, turn, x, y, z));
        });
        return UseMath.look(eye, palm, near.boxes, others);
    }

    /** Where Hytale's interact key finds a block: open doors have a place of their own for that. */
    private static List<double[]> target(BlockType type, int turn, int x, int y, int z) {
        final boolean own = type.getInteractionHitboxType() != null;
        return HeadCheck.boxesOf(own ? type.getInteractionHitboxTypeIndex() : type.getHitboxTypeIndex(), turn, x, y, z);
    }

    /** What a hand uses by grabbing it. Not chairs and beds: a hand resting on one would sit you down. */
    private static boolean grabbed(BlockType type) {
        if (type.getSeats() != null || type.getBeds() != null) return false;
        return type.getInteractions() != null && type.getInteractions().containsKey(InteractionType.Use)
                || type.getGathering() != null && type.getGathering().isHarvestable();
    }
}
