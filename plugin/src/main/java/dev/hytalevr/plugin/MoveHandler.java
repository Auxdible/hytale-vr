package dev.hytalevr.plugin;

import com.hypixel.hytale.component.Ref;
import com.hypixel.hytale.component.Store;
import com.hypixel.hytale.math.vector.Transform;
import com.hypixel.hytale.protocol.BlockMaterial;
import com.hypixel.hytale.protocol.ChangeVelocityType;
import com.hypixel.hytale.protocol.InteractionType;
import com.hypixel.hytale.protocol.MovementStates;
import com.hypixel.hytale.server.core.asset.type.blocktype.config.BlockType;
import com.hypixel.hytale.server.core.entity.movement.MovementStatesComponent;
import com.hypixel.hytale.server.core.modules.entity.component.TransformComponent;
import com.hypixel.hytale.server.core.modules.entity.damage.DeathComponent;
import com.hypixel.hytale.server.core.modules.physics.component.Velocity;
import com.hypixel.hytale.server.core.universe.PlayerRef;
import com.hypixel.hytale.server.core.universe.world.World;
import com.hypixel.hytale.server.core.universe.world.storage.EntityStore;
import com.hypixel.hytale.server.core.util.TargetUtil;
import java.util.List;
import org.joml.Vector3d;

/**
 * Climbing by taking hold of blocks, and swimming with your arms. It only ever
 * sets the player's speed, as a knockback does, so Hytale's own collision keeps
 * them out of walls. When the VR mod stops asking, they just fall.
 */
final class MoveHandler {
    /** A hold not heard of for this long is over. */
    private static final long STALE_NANOS = 400_000_000L;
    /** Longest it may take to get over a ledge. */
    private static final long OVER_NANOS = 1_200_000_000L;

    private static Ref<EntityStore> who;
    private static int holding;          // the hand that has the hold, 0 none
    private static int lost;             // the hand whose hold broke, until it lets go
    private static double[] anchor;      // where it took hold
    private static double[] over;        // where the feet go over a ledge
    private static long overSince, heard;

    private MoveHandler() {}

    /**
     * Must run on the player's world thread. Returns "touch state swim": which
     * hands could take hold (1 left + 2 right), "none", "hold", "over" (going
     * over a ledge, keep asking) or "lost", and 1 while strokes swim.
     */
    static String handle(PlayerRef playerRef, World world, MoveMessage message) {
        final Ref<EntityStore> player = playerRef.getReference();
        if (player == null || !player.isValid()) return "0 none 0";
        final Store<EntityStore> store = world.getEntityStore().getStore();
        final long now = System.nanoTime();
        if (!player.equals(who) || now - heard > STALE_NANOS) {
            holding = lost = 0;
            over = null;
        }
        who = player;
        heard = now;

        final MovementStatesComponent movement = store.getComponent(player, MovementStatesComponent.getComponentType());
        final MovementStates states = movement != null ? movement.getMovementStates() : null;
        final String doing = SwingHandler.heldState(player, store);
        final TransformComponent transform = store.getComponent(player, TransformComponent.getComponentType());
        final Velocity velocity = store.getComponent(player, Velocity.getComponentType());
        final Transform look = TargetUtil.getLook(player, store);
        if (states == null || transform == null || velocity == null || look == null || states.flying || states.sleeping
                || states.sitting || doing.contains("+mounted") || doing.contains("+gliding")
                || store.getComponent(player, DeathComponent.getComponentType()) != null) {
            return stop(message);
        }
        final Vector3d way = look.getDirection();
        final double[] serverLook = RayMath.normalize(way.x, way.y, way.z);
        final AxisMapping axes = serverLook != null ? HeadCheck.AXES.note(message.look(), serverLook) : null;
        if (axes == null) return stop(message);

        final Vector3d at = transform.getPosition(), eyeAt = look.getPosition();
        final double[] feet = {at.x, at.y, at.z}, eye = {eyeAt.x, eyeAt.y, eyeAt.z};
        final double[][] palms = {add(eye, axes.apply(message.left())), add(eye, axes.apply(message.right()))};
        final double[] handSpeed = axes.apply(message.speed());

        final boolean swims = (states.swimming || states.inFluid) && !states.onGround;
        final String swim = swims ? " 1" : " 0";
        if (over != null) {
            final double[] speed = now - overSince > OVER_NANOS ? null : ClimbMath.overSpeed(feet, over);
            if (speed != null) {
                set(velocity, speed);
                return "0 over" + swim;
            }
            over = null;
            holding = 0;
            lost = message.hold();  // take hold again to go on
            set(velocity, new double[3]);
            return "0 lost" + swim;
        }

        int touch = 0;
        for (int hand = 1; hand <= 2; hand++) {
            if ((message.hands() & hand) != 0 && touches(world, palms[hand - 1], message.climb())) touch |= hand;
        }
        final int hand = message.hold();
        if (hand != lost) lost = 0;
        if (hand != 0 && hand != holding && lost == 0) {
            // Taken hold, or moved over to the other hand.
            final double[] drifted = holding != 0 && (touch & hand) == 0
                    ? ClimbMath.grasp(palms[hand - 1], holds(world, palms[hand - 1], message.climb(), ClimbMath.HANDOVER),
                            ClimbMath.HANDOVER) : null;
            if ((touch & hand) != 0 || drifted != null) {
                holding = hand;
                anchor = drifted != null ? drifted : palms[hand - 1];
            } else {
                holding = 0;
                lost = hand;
            }
        } else if (hand == 0 && holding != 0) {
            holding = 0;
            set(velocity, ClimbMath.fling(handSpeed));
        }
        if (hand != 0 && holding == hand) {
            // Where it took hold may have been broken since.
            final double[] speed = touches(world, anchor, message.climb())
                    ? ClimbMath.hold(anchor, palms[hand - 1], handSpeed) : null;
            if (speed == null) {
                holding = 0;
                lost = hand;
            } else {
                over = ClimbMath.over(feet, eye, anchor, solidAround(world, feet, anchor));
                overSince = now;
                set(velocity, speed);
                return touch + (over != null ? " over" : " hold") + swim;
            }
        }
        if (hand != 0) return touch + " lost" + swim;
        if (swims) {
            final Vector3d moving = velocity.getClientVelocity();
            final double[] push = ClimbMath.stroke(new double[] {moving.x, moving.y, moving.z},
                    axes.apply(message.push()));
            if (push != null) velocity.addInstruction(new Vector3d(push[0], push[1], push[2]), null, ChangeVelocityType.Add);
        }
        return touch + " none" + swim;
    }

    private static String stop(MoveMessage message) {
        holding = 0;
        over = null;
        lost = message.hold();
        return message.hold() != 0 ? "0 lost 0" : "0 none 0";
    }

    private static void set(Velocity velocity, double[] speed) {
        velocity.addInstruction(new Vector3d(speed[0], speed[1], speed[2]), null, ChangeVelocityType.Set);
    }

    private static double[] add(double[] a, double[] b) {
        return new double[] {a[0] + b[0], a[1] + b[1], a[2] + b[2]};
    }

    private static boolean touches(World world, double[] palm, int climb) {
        if (climb == 0) return false;
        if (ClimbMath.nearest(palm, holds(world, palm, 1, ClimbMath.TOUCH_LADDER)) <= ClimbMath.TOUCH_LADDER) return true;
        return climb == 2 && ClimbMath.nearest(palm, holds(world, palm, 2, ClimbMath.TOUCH)) <= ClimbMath.TOUCH;
    }

    /** What can be held this near a point: ladders and vines, and with climb 2 any solid block. */
    private static List<double[]> holds(World world, double[] at, int climb, double reach) {
        return HeadCheck.boxes(world.getChunkStore(), at, at, reach, type -> !usable(type)
                && (climbable(type) || (climb == 2 && type.getMaterial() == BlockMaterial.Solid)));
    }

    private static boolean climbable(BlockType type) {
        return type.getMovementSettings() != null && type.getMovementSettings().isClimbable();
    }

    /** Doors, chests and benches: the grip opens those instead. */
    private static boolean usable(BlockType type) {
        return type.getInteractions() != null && type.getInteractions().containsKey(InteractionType.Use);
    }

    /** Everything the body could bump into on its way over a ledge. */
    private static List<double[]> solidAround(World world, double[] feet, double[] ledge) {
        final double[] low = {feet[0], feet[1], feet[2]};
        final double[] high = {ledge[0], ledge[1] + 0.4 + ClimbMath.HEIGHT, ledge[2]};
        return HeadCheck.boxes(world.getChunkStore(), low, high, 0.7, type -> type.getMaterial() == BlockMaterial.Solid);
    }
}
