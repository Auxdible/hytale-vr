package dev.hytalevr.plugin;

import com.hypixel.hytale.component.Ref;
import com.hypixel.hytale.component.Store;
import com.hypixel.hytale.math.vector.Transform;
import com.hypixel.hytale.protocol.BlockMaterial;
import com.hypixel.hytale.protocol.ChangeVelocityType;
import com.hypixel.hytale.protocol.InteractionType;
import com.hypixel.hytale.protocol.MovementStates;
import com.hypixel.hytale.protocol.VelocityThresholdStyle;
import com.hypixel.hytale.server.core.asset.type.blocktype.config.BlockType;
import com.hypixel.hytale.server.core.entity.movement.MovementStatesComponent;
import com.hypixel.hytale.server.core.modules.entity.component.TransformComponent;
import com.hypixel.hytale.server.core.modules.entity.damage.DeathComponent;
import com.hypixel.hytale.server.core.modules.physics.component.Velocity;
import com.hypixel.hytale.server.core.modules.splitvelocity.VelocityConfig;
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
 *
 * Speeds go out with a VelocityConfig. Without one, Hytale's client makes it part
 * of the player's own speed: of an Add only a small share arrives, and walking or
 * swimming takes 18% off sideways at each of its 60 steps a second, so a stroke is gone
 * before it shows. With one it's kept apart, on top of the player's own speed,
 * and slows only as the config says.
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
    private static double level, lowest;  // how high your eyes are while you hold on, and were at the least
    private static double[] glide = new double[3];  // what's left of the strokes' speed
    private static double lift;          // and of what keeps you from sinking
    private static long strokeAt;

    private static final VelocityConfig HOLD = config(0.97f);
    private static final VelocityConfig FLING = config(0.98f);
    private static final VelocityConfig SWIM = config((float) ClimbMath.GLIDE);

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
            glide = new double[3];
            lift = 0;
            strokeAt = now - 10_000_000_000L;
        }
        glide = ClimbMath.glide(glide, (now - heard) * 1e-9);
        lift = ClimbMath.glide(new double[] {0, lift, 0}, (now - heard) * 1e-9)[1];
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
            return stop(message, velocity);
        }
        final Vector3d way = look.getDirection();
        final double[] serverLook = RayMath.normalize(way.x, way.y, way.z);
        final AxisMapping axes = serverLook != null ? HeadCheck.AXES.note(message.look(), serverLook) : null;
        if (axes == null) return stop(message, velocity);

        final Vector3d at = transform.getPosition(), eyeAt = look.getPosition();
        final double[] feet = {at.x, at.y, at.z}, eye = {eyeAt.x, eyeAt.y, eyeAt.z};
        final double[][] palms = {add(eye, axes.apply(message.left())), add(eye, axes.apply(message.right()))};
        final double[] asked = axes.apply(message.speed());

        final boolean swims = states.swimming || (states.inFluid && !states.onGround);
        final String swim = swims ? " 1" : " 0";
        if (over != null) {
            final double[] speed = now - overSince > OVER_NANOS ? null : ClimbMath.overSpeed(feet, over);
            if (speed != null) {
                set(velocity, speed, HOLD);
                return "0 over" + swim;
            }
            over = null;
            holding = 0;
            lost = message.hold();  // take hold again to go on
            set(velocity, new double[3], HOLD);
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
                if (holding == 0) lowest = eye[1];  // from one hand to the other is still one pull
                holding = hand;
                anchor = drifted != null ? drifted : palms[hand - 1];
            } else {
                if (holding != 0 && letGo(world, velocity, feet, serverLook, asked, now)) return "0 over" + swim;
                lost = hand;
            }
        } else if (hand == 0 && holding != 0) {
            if (letGo(world, velocity, feet, serverLook, asked, now)) return "0 over" + swim;
        }
        if (hand != 0 && holding == hand) {
            // Where it took hold may have been broken since.
            final double[] speed = touches(world, anchor, message.climb())
                    ? ClimbMath.hold(anchor, palms[hand - 1], asked) : null;
            if (speed == null) {
                if (letGo(world, velocity, feet, serverLook, asked, now)) return "0 over" + swim;
                lost = hand;
            } else {
                final List<double[]> solid = solidAround(world, feet, anchor);
                level = ClimbMath.eyeLevel(eye[1], asked[1]);
                lowest = Math.min(lowest, level);
                // Only pulling yourself up gets you over a ledge, not going along it.
                over = level - lowest >= ClimbMath.PULLED && ClimbMath.pulls(feet, anchor, speed)
                        ? ClimbMath.over(feet, level, ClimbMath.OVER, serverLook, anchor, solid) : null;
                overSince = now;
                final double[] go = speed.clone();
                if (!states.onGround && !states.inFluid && !states.climbing) go[1] += ClimbMath.LIFT;
                set(velocity, ClimbMath.along(feet, go, solid), HOLD);
                return touch + (over != null ? " over" : " hold") + swim;
            }
        }
        if (hand != 0) return touch + " lost" + swim;
        if (swims) {
            final double[] push = ClimbMath.stroke(glide, axes.apply(message.push()));
            if (push != null) {
                glide = add(glide, push);
                velocity.addInstruction(new Vector3d(push[0], push[1], push[2]), SWIM, ChangeVelocityType.Add);
                strokeAt = now;
            }
            // Swimming keeps you up, not only strokes that push down.
            final double up = states.swimming ? ClimbMath.afloat(lift, (now - strokeAt) * 1e-9, glide[1]) : 0;
            if (up > 0) {
                lift += up;
                velocity.addInstruction(new Vector3d(0, up, 0), SWIM, ChangeVelocityType.Add);
            }
        }
        return touch + " none" + swim;
    }

    /**
     * The hand is off its hold. Pulled up to a ledge's height you get over it,
     * rather than dropping back down from where you already look over it.
     * Otherwise you go the way the hand threw you. Returns whether you go over.
     */
    private static boolean letGo(World world, Velocity velocity, double[] feet, double[] look, double[] asked, long now) {
        holding = 0;
        if (level - lowest >= ClimbMath.PULLED && !ClimbMath.pushesOff(feet, anchor, asked)) {
            over = ClimbMath.over(feet, level, ClimbMath.OVER_LET_GO, look, anchor, solidAround(world, feet, anchor));
            overSince = now;
            final double[] speed = over != null ? ClimbMath.overSpeed(feet, over) : null;
            if (speed != null) {
                set(velocity, speed, HOLD);
                return true;
            }
            over = null;
        }
        set(velocity, ClimbMath.fling(asked), FLING);
        return false;
    }

    private static String stop(MoveMessage message, Velocity velocity) {
        if (velocity != null && (holding != 0 || over != null)) set(velocity, new double[3], FLING);
        holding = 0;
        over = null;
        lost = message.hold();
        return message.hold() != 0 ? "0 lost 0" : "0 none 0";
    }

    /** Takes the place of the player's speed and of every push before it, strokes too. */
    private static void set(Velocity velocity, double[] speed, VelocityConfig config) {
        glide = new double[3];
        lift = 0;
        // A Set with a config leaves the player's own speed alone, and gravity adds to that one.
        velocity.addInstruction(new Vector3d(), null, ChangeVelocityType.Set);
        velocity.addInstruction(new Vector3d(speed[0], speed[1], speed[2]), config, ChangeVelocityType.Set);
    }

    /** A push that keeps this much of its speed after each of the client's steps, whatever the player does. */
    private static VelocityConfig config(float kept) {
        final VelocityConfig config = new VelocityConfig();
        config.setGroundResistance(kept);
        config.setGroundResistanceMax(kept);
        config.setAirResistance(kept);
        config.setAirResistanceMax(kept);
        config.setThreshold(0);
        config.setStyle(VelocityThresholdStyle.Linear);
        return config;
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
    static boolean usable(BlockType type) {
        return type.getInteractions() != null && type.getInteractions().containsKey(InteractionType.Use);
    }

    /** Everything the body could bump into, also on its way over a ledge. */
    private static List<double[]> solidAround(World world, double[] feet, double[] ledge) {
        final double[] high = {ledge[0], Math.max(feet[1], ledge[1] + ClimbMath.TOP_ABOVE) + ClimbMath.HEIGHT, ledge[2]};
        return HeadCheck.boxes(world.getChunkStore(), feet, high, 1.1, type -> type.getMaterial() == BlockMaterial.Solid);
    }
}
