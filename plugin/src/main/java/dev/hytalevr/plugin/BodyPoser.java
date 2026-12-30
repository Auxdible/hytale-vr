package dev.hytalevr.plugin;

import com.hypixel.hytale.component.ArchetypeChunk;
import com.hypixel.hytale.component.CommandBuffer;
import com.hypixel.hytale.component.Ref;
import com.hypixel.hytale.component.Store;
import com.hypixel.hytale.component.SystemGroup;
import com.hypixel.hytale.component.dependency.Dependency;
import com.hypixel.hytale.component.dependency.Order;
import com.hypixel.hytale.component.dependency.SystemDependency;
import com.hypixel.hytale.component.query.Query;
import com.hypixel.hytale.component.system.tick.EntityTickingSystem;
import com.hypixel.hytale.math.vector.Transform;
import com.hypixel.hytale.protocol.AnimationSet;
import com.hypixel.hytale.protocol.AnimationSlot;
import com.hypixel.hytale.protocol.CameraNode;
import com.hypixel.hytale.protocol.Direction;
import com.hypixel.hytale.protocol.Model;
import com.hypixel.hytale.protocol.MovementStates;
import com.hypixel.hytale.protocol.PlayerSkinUpdate;
import com.hypixel.hytale.protocol.Rangef;
import com.hypixel.hytale.protocol.packets.entities.EntityUpdates;
import com.hypixel.hytale.protocol.packets.entities.PlayAnimation;
import com.hypixel.hytale.server.core.asset.common.CommonAsset;
import com.hypixel.hytale.server.core.asset.common.CommonAssetRegistry;
import com.hypixel.hytale.server.core.asset.type.item.config.Item;
import com.hypixel.hytale.server.core.asset.type.itemanimation.config.ItemPlayerAnimations;
import com.hypixel.hytale.server.core.asset.type.model.config.camera.CameraAxis;
import com.hypixel.hytale.server.core.asset.type.model.config.camera.CameraSettings;
import com.hypixel.hytale.server.core.entity.movement.MovementStatesComponent;
import com.hypixel.hytale.server.core.inventory.ItemStack;
import com.hypixel.hytale.server.core.modules.entity.component.EntityScaleComponent;
import com.hypixel.hytale.server.core.modules.entity.component.HeadRotation;
import com.hypixel.hytale.server.core.modules.entity.component.ModelComponent;
import com.hypixel.hytale.server.core.modules.entity.component.TransformComponent;
import com.hypixel.hytale.server.core.modules.entity.damage.DeathComponent;
import com.hypixel.hytale.server.core.modules.entity.player.PlayerSkinComponent;
import com.hypixel.hytale.server.core.modules.entity.system.TransformSystems;
import com.hypixel.hytale.server.core.modules.entity.tracker.EntityTrackerSystems;
import com.hypixel.hytale.server.core.modules.entity.tracker.NetworkId;
import com.hypixel.hytale.server.core.universe.PlayerRef;
import com.hypixel.hytale.server.core.universe.world.PlayerUtil;
import com.hypixel.hytale.server.core.universe.world.storage.EntityStore;
import com.hypixel.hytale.server.core.util.TargetUtil;
import java.lang.foreign.MemorySegment;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.Objects;
import java.util.Set;
import java.util.UUID;
import java.util.concurrent.CompletableFuture;
import java.util.function.Consumer;
import java.util.function.Function;
import org.joml.Vector3d;

/**
 * Shows the other players where a VR player's hands are. They need no mod:
 * their games get the still poses of {@link ArmPoses} along with Hytale's own
 * files when they join, and play them on the VR player's body as {@link
 * ArmPlan} picks. The head and body turn with the headset, not with Hytale's
 * camera, which also turns to whatever the hand points at.
 *
 * <p>Each part has a slot of its own among the animations that play at once.
 * All three are above Hytale's own arm swings and below its emotes.
 */
final class BodyPoser {
    private static final AnimationSlot[] SLOTS =
            {AnimationSlot.ServerAction, AnimationSlot.Face, AnimationSlot.Status};
    private static final int RIGHT_ARM = 0, LEFT_ARM = 1, RIGHT_WRIST = 2;

    private static final float WRIST_BLEND = 0.15f;
    /** Hytale stops the poses when it ends an attack or shows a hurt, so they're sent again this often. */
    private static final double REFRESH_SECONDS = 0.15;
    /** A game must have got the player's own model from Hytale before ours, or Hytale's would replace it. */
    private static final long SETTLE_NANOS = 400_000_000L;
    /** Without news from the mod for this long, the arms go back to Hytale's. */
    static final long STALE_NANOS = 1_000_000_000L;

    /** What one other player's game was told. */
    private static final class Viewer {
        int entity;
        ModelComponent model;
        float scale;
        long since;
        boolean ready;
        final String[] playing = new String[SLOTS.length];
        final long[] sent = new long[SLOTS.length];
        long seen;
    }

    private final Map<UUID, Viewer> viewers = new HashMap<>();
    /** The same for every player. */
    private static volatile Map<String, AnimationSet> poses;
    private final ArmPlan right = new ArmPlan(), left = new ArmPlan();
    private int wrist = -1;
    private Bearing bearing = new Bearing();
    private BodyMessage latest;
    private long heard;
    private long ticked;
    private PlayerRef posed;

    /** Adds the poses to the files every game gets when it joins, so this has to run while the server starts. */
    static void register() {
        for (Made file : makeFiles()) CommonAssetRegistry.addCommonAsset("HytaleVR", file);
        poses = makePoses();
    }

    static List<Made> makeFiles() {
        final List<Made> files = new ArrayList<>();
        for (int i = 0; i < ArmPoses.ARMS.size(); i++) {
            files.add(file(ArmPoses.armName(true, i), ArmPoses.armFile(true, i)));
            files.add(file(ArmPoses.armName(false, i), ArmPoses.armFile(false, i)));
        }
        files.add(file(ArmPoses.STILL, ArmPoses.stillFile()));
        for (int i = 0; i < ArmPoses.WRISTS.size(); i++) files.add(file(ArmPoses.wristName(i), ArmPoses.wristFile(i)));
        return files;
    }

    static Map<String, AnimationSet> makePoses() {
        final Map<String, AnimationSet> made = new HashMap<>();
        for (int i = 0; i < ArmPoses.ARMS.size(); i++) {
            for (int blend = 0; blend < ArmPlan.BLENDS.length; blend++) {
                final float seconds = (float) ArmPlan.BLENDS[blend];
                for (boolean right : new boolean[] {true, false}) {
                    add(made, armSet(right, i, blend), ArmPoses.armName(right, i), seconds);
                }
            }
        }
        add(made, ArmPoses.STILL, ArmPoses.STILL, WRIST_BLEND);
        for (int i = 0; i < ArmPoses.WRISTS.size(); i++) {
            add(made, ArmPoses.wristName(i), ArmPoses.wristName(i), WRIST_BLEND);
        }
        return made;
    }

    private static Made file(String name, String text) {
        return new Made(ArmPoses.path(name), text.getBytes(StandardCharsets.UTF_8));
    }

    private static void add(Map<String, AnimationSet> poses, String name, String file, float seconds) {
        poses.put(name, ModelPackets.loop(name, ArmPoses.path(file), seconds));
    }

    /** One arm pose with one of the times to blend to it. */
    private static String armSet(boolean right, int arm, int blend) {
        return ArmPoses.armName(right, arm) + "_" + blend;
    }

    /** A file that only exists in memory. */
    static final class Made extends CommonAsset {
        private final byte[] bytes;

        Made(String name, byte[] bytes) {
            super(name, bytes);
            this.bytes = bytes;
        }

        @Override
        protected CompletableFuture<byte[]> getBlob0() {
            return CompletableFuture.completedFuture(bytes);
        }

        @Override
        protected MemorySegment readBlobPrefix(int length) {
            return MemorySegment.ofArray(bytes).asSlice(0, Math.min(length, bytes.length));
        }
    }

    /** Takes what the mod last said, for the next tick. */
    synchronized void hear(PlayerRef player, BodyMessage body) {
        if (player != posed) {
            viewers.clear();
            bearing = new Bearing();
            letGo();
        }
        posed = player;
        latest = body;
        heard = System.nanoTime();
    }

    private void letGo() {
        right.stop();
        left.stop();
        wrist = -1;
    }

    /** Shows the player to everyone who sees them, once a tick on their world's thread. */
    private synchronized void tick(Ref<EntityStore> player, TransformComponent transform, Store<EntityStore> store) {
        if (poses == null || posed == null || !player.equals(posed.getReference())) return;
        final long time = System.nanoTime();
        final double passed = Math.min(0.2, (time - ticked) * 1e-9);
        ticked = time;
        final BodyMessage body = latest;
        final AxisMapping axes = axes(player, store, body);
        // A dead body lies as Hytale lays it, and without news from the mod it all goes back to Hytale's.
        final boolean gone = time - heard > STALE_NANOS;
        if (gone || axes == null || asHytaleLays(player, store)) {
            letGo();
            show(player, store, time, false);
            if (gone) {
                viewers.clear();
                posed = null;
            }
            return;
        }

        final Bearing.Item item = held(player, store);
        final Bearing.Head real = Bearing.head(axes.apply(body.ahead()), axes.apply(body.top()));
        // Past what the item allows, the other games would tip the whole body over.
        final Bearing.Head head =
                new Bearing.Head(real.yaw(), Math.clamp(real.pitch(), item.down(), item.up()), real.roll());
        final double yaw = turnBody(player, transform, store, head, item, passed);
        // Hytale has just written its own turn here and queued it; the packet is made after this.
        final Direction look = transform.getSentTransform().lookOrientation;
        look.yaw = (float) head.yaw();
        look.pitch = (float) head.pitch();
        look.roll = (float) head.roll();
        transform.getSentTransform().bodyOrientation.yaw = (float) yaw;

        final double aside = Bearing.wrap(head.yaw() - yaw);
        final double[] ahead = Bearing.way(yaw + Bearing.torso(item, aside, head.pitch(), head.roll()));
        final double shoulder = Bearing.shoulder(aside, head.pitch(), head.roll());
        pose(axes, body, ahead, item.rightShoulder() ? shoulder : 0, item.leftShoulder() ? shoulder : 0, time * 1e-9);
        show(player, store, time, true);
    }

    private AxisMapping axes(Ref<EntityStore> player, Store<EntityStore> store, BodyMessage body) {
        final Transform look = TargetUtil.getLook(player, store);
        final Vector3d to = look != null ? look.getDirection() : null;
        final double[] serverLook = to != null ? RayMath.normalize(to.x, to.y, to.z) : null;
        return serverLook != null ? HeadCheck.axes(posed).note(body.look(), serverLook) : null;
    }

    private static boolean asHytaleLays(Ref<EntityStore> player, Store<EntityStore> store) {
        final MovementStates moves = moves(player, store);
        return moves != null && moves.sleeping
                || store.getComponent(player, DeathComponent.getComponentType()) != null;
    }

    private static MovementStates moves(Ref<EntityStore> player, Store<EntityStore> store) {
        final MovementStatesComponent component =
                store.getComponent(player, MovementStatesComponent.getComponentType());
        return component != null ? component.getMovementStates() : null;
    }

    private double turnBody(Ref<EntityStore> player, TransformComponent transform, Store<EntityStore> store,
            Bearing.Head head, Bearing.Item item, double seconds) {
        final double hytales = transform.getSentTransform().bodyOrientation.yaw;
        final MovementStates moves = moves(player, store);
        final HeadRotation look = store.getComponent(player, HeadRotation.getComponentType());
        if (moves == null || look == null) return bearing.follow(hytales);
        // What the body lies or sits on turns it.
        if (moves.climbing || moves.swimming || moves.gliding || moves.mounting || moves.sitting || moves.passenger
                || moves.rolling || moves.mantling) {
            return bearing.follow(hytales);
        }
        final double aside = Bearing.wrap(hytales - look.getRotation().yaw());
        return bearing.turn(head.yaw(), aside, !moves.horizontalIdle, item.mostYaw(), seconds);
    }

    /** What the other games turn with the player's look, as the held item's animations say. */
    private static Bearing.Item held(Ref<EntityStore> player, Store<EntityStore> store) {
        final ItemStack stack = SwingHandler.heldItem(player, store);
        final Item item = stack != null ? stack.getItem() : null;
        CameraSettings camera = item != null ? camera(item.getPlayerAnimationsId()) : null;
        if (camera == null) camera = camera(ItemPlayerAnimations.DEFAULT_ID);
        if (camera == null) return Bearing.Item.NONE;
        final CameraAxis yaw = camera.getYaw(), pitch = camera.getPitch();
        final Rangef sideways = yaw != null ? yaw.getAngleRange() : null;
        final Rangef upward = pitch != null ? pitch.getAngleRange() : null;
        final Bearing.Item none = Bearing.Item.NONE;
        return new Bearing.Item(turns(yaw, CameraNode.Belly), turns(pitch, CameraNode.RShoulder),
                turns(pitch, CameraNode.LShoulder),
                sideways != null ? Math.toRadians(Math.min(Math.abs(sideways.min), Math.abs(sideways.max)))
                        : none.mostYaw(),
                upward != null ? Math.toRadians(upward.min) : none.down(),
                upward != null ? Math.toRadians(upward.max) : none.up());
    }

    private static CameraSettings camera(String animations) {
        final ItemPlayerAnimations found =
                animations != null ? ItemPlayerAnimations.getAssetMap().getAsset(animations) : null;
        return found != null ? found.getCamera() : null;
    }

    private static boolean turns(CameraAxis axis, CameraNode node) {
        return axis != null && axis.getTargetNodes() != null && Arrays.asList(axis.getTargetNodes()).contains(node);
    }

    /**
     * Has the arms follow the hands, or let go of one that isn't tracked.
     *
     * @param ahead where the torso faces
     * @param rightTurn how far the other games turn that shoulder, taken back out here
     */
    private void pose(AxisMapping axes, BodyMessage body, double[] ahead, double rightTurn, double leftTurn,
            double seconds) {
        final BodyMessage.Hand rightHand = body.right(), leftHand = body.left();
        if (rightHand != null) {
            final double[] back = Bearing.about(-rightTurn);
            right.follow(ArmPoses.rotate(back,
                    ArmPoses.fromShoulder(ArmPoses.toModel(axes.apply(rightHand.palm()), ahead))), seconds);
            // The wrist gets there while the arm still moves.
            wrist = ArmPoses.nearestWrist(right.hand(seconds + WRIST_BLEND / 2),
                    ArmPoses.rotate(back, ArmPoses.toModel(axes.apply(rightHand.fingers()), ahead)),
                    ArmPoses.rotate(back, ArmPoses.toModel(axes.apply(rightHand.thumb()), ahead)), wrist);
        } else {
            right.stop();
            wrist = -1;
        }
        if (leftHand != null) {
            final double[] fromHead = ArmPoses.toModel(axes.apply(leftHand.palm()), ahead);
            left.follow(ArmPoses.rotate(Bearing.about(-leftTurn),
                    ArmPoses.fromShoulder(ArmPoses.mirrorPoint(fromHead))), seconds);
        } else {
            left.stop();
        }
    }

    /** @param ours false to give the body back to Hytale */
    private void show(Ref<EntityStore> player, Store<EntityStore> store, long time, boolean ours) {
        final NetworkId id = store.getComponent(player, NetworkId.getComponentType());
        final ModelComponent model = store.getComponent(player, ModelComponent.getComponentType());
        if (id == null || model == null) return;
        final PlayerSkinComponent skin = store.getComponent(player, PlayerSkinComponent.getComponentType());
        final float scale = ModelPackets.scale(store.getComponent(player, EntityScaleComponent.getComponentType()));
        final String[] wanted = new String[SLOTS.length];
        final double[] blends = {WRIST_BLEND, 0, WRIST_BLEND};
        if (right.pose() >= 0) {
            wanted[RIGHT_ARM] = armSet(true, right.pose(), right.blend());
            blends[RIGHT_ARM] = ArmPlan.BLENDS[right.blend()];
        } else if (ours) {
            wanted[RIGHT_ARM] = ArmPoses.STILL;
        }
        if (left.pose() >= 0) {
            wanted[LEFT_ARM] = armSet(false, left.pose(), left.blend());
            blends[LEFT_ARM] = ArmPlan.BLENDS[left.blend()];
        }
        if (wrist >= 0) wanted[RIGHT_WRIST] = ArmPoses.wristName(wrist);

        PlayerUtil.forEachPlayerThatCanSeeEntity(player, (ref, other, accessor) -> {
            Viewer viewer = viewers.get(other.getUuid());
            if (viewer == null || viewer.entity != id.getId() || viewer.model != model || viewer.scale != scale) {
                viewer = new Viewer();
                viewer.entity = id.getId();
                viewer.model = model;
                viewer.scale = scale;
                viewer.since = time;
                viewers.put(other.getUuid(), viewer);
            }
            viewer.seen = time;
            if (!viewer.ready) {
                if (time - viewer.since < SETTLE_NANOS) return;
                other.getPacketHandler().writeNoCache(withPoses(id.getId(), model, scale, skin));
                viewer.ready = true;
            }
            play(other, viewer, wanted, blends, time);
        }, player, store);
        // Whoever comes back into sight gets Hytale's own model again.
        viewers.values().removeIf(viewer -> viewer.seen != time);
    }

    private static void play(PlayerRef other, Viewer viewer, String[] wanted, double[] blends, long time) {
        for (int part = 0; part < SLOTS.length; part++) {
            if (Objects.equals(wanted[part], viewer.playing[part])) {
                // Not before the blend is through, or it would start over.
                final double since = (time - viewer.sent[part]) * 1e-9;
                if (wanted[part] == null || since < Math.max(blends[part], REFRESH_SECONDS)) continue;
            }
            viewer.playing[part] = wanted[part];
            viewer.sent[part] = time;
            other.getPacketHandler().writeNoCache(new PlayAnimation(viewer.entity, null, wanted[part], SLOTS[part]));
        }
    }

    /** The player's own look, with our poses among the model's animations. */
    static Model withPoses(Model own, Map<String, AnimationSet> poses) {
        // The packet is shared with Hytale, so change a copy.
        final Model model = new Model(own);
        final Map<String, AnimationSet> all = new HashMap<>(poses);
        if (model.animationSets != null) all.putAll(model.animationSets);
        model.animationSets = all;
        return model;
    }

    private EntityUpdates withPoses(int entity, ModelComponent own, float scale, PlayerSkinComponent skin) {
        final Model model = withPoses(own.getModel().toPacket(), poses);
        // A new model comes without the player's skin and clothes.
        return ModelPackets.of(entity, model, scale, skin != null ? new PlayerSkinUpdate(skin.getPlayerSkin()) : null);
    }

    /**
     * Runs each tick between Hytale working out where everyone is and sending
     * it. What it put down as sent is what goes out, so changing that shows the
     * others another turn without moving the player. Hytale sees the
     * difference a tick later and starts over, so its own turn comes back
     * without us.
     */
    static final class Ticks extends EntityTickingSystem<EntityStore> {
        private final Function<PlayerRef, BodyPoser> posers;
        private final Consumer<Throwable> onFailure;
        private boolean failed;

        /**
         * @param posers a player's own, or null when they aren't in a headset
         * @param onFailure told once, when bodies go back to Hytale's
         */
        Ticks(Function<PlayerRef, BodyPoser> posers, Consumer<Throwable> onFailure) {
            this.posers = posers;
            this.onFailure = onFailure;
        }

        @Override
        public Query<EntityStore> getQuery() {
            return Query.and(PlayerRef.getComponentType(), TransformComponent.getComponentType());
        }

        @Override
        public SystemGroup<EntityStore> getGroup() {
            return EntityTrackerSystems.QUEUE_UPDATE_GROUP;
        }

        @Override
        public Set<Dependency<EntityStore>> getDependencies() {
            return Set.of(new SystemDependency<>(Order.AFTER, TransformSystems.EntityTrackerUpdate.class));
        }

        @Override
        public boolean isParallel(int chunkSize, int tasks) {
            return false;
        }

        @Override
        public void tick(float seconds, int index, ArchetypeChunk<EntityStore> chunk, Store<EntityStore> store,
                CommandBuffer<EntityStore> commands) {
            if (failed) return;
            try {
                final PlayerRef player = chunk.getComponent(index, PlayerRef.getComponentType());
                final BodyPoser poser = player != null ? posers.apply(player) : null;
                if (poser == null) return;
                final TransformComponent transform = chunk.getComponent(index, TransformComponent.getComponentType());
                if (transform != null) poser.tick(chunk.getReferenceTo(index), transform, store);
            } catch (RuntimeException | LinkageError e) {
                failed = true;
                onFailure.accept(e);
            }
        }
    }
}
