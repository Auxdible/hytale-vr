package dev.hytalevr.plugin;

import com.hypixel.hytale.component.Ref;
import com.hypixel.hytale.component.Store;
import com.hypixel.hytale.math.vector.Transform;
import com.hypixel.hytale.protocol.AnimationSet;
import com.hypixel.hytale.protocol.AnimationSlot;
import com.hypixel.hytale.protocol.Model;
import com.hypixel.hytale.protocol.PlayerSkinUpdate;
import com.hypixel.hytale.protocol.packets.entities.EntityUpdates;
import com.hypixel.hytale.protocol.packets.entities.PlayAnimation;
import com.hypixel.hytale.server.core.asset.common.CommonAsset;
import com.hypixel.hytale.server.core.asset.common.CommonAssetRegistry;
import com.hypixel.hytale.server.core.modules.entity.component.EntityScaleComponent;
import com.hypixel.hytale.server.core.modules.entity.component.HeadRotation;
import com.hypixel.hytale.server.core.modules.entity.component.ModelComponent;
import com.hypixel.hytale.server.core.modules.entity.component.TransformComponent;
import com.hypixel.hytale.server.core.modules.entity.damage.DeathComponent;
import com.hypixel.hytale.server.core.modules.entity.player.PlayerSkinComponent;
import com.hypixel.hytale.server.core.modules.entity.tracker.NetworkId;
import com.hypixel.hytale.server.core.universe.PlayerRef;
import com.hypixel.hytale.server.core.universe.world.PlayerUtil;
import com.hypixel.hytale.server.core.universe.world.World;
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
import java.util.UUID;
import java.util.concurrent.CompletableFuture;
import org.joml.Vector3d;

/**
 * Shows the other players where a VR player's hands are. They need no mod:
 * their games get the still poses of {@link ArmPoses} along with Hytale's own
 * files when they join, and play the nearest one on the VR player's body.
 *
 * <p>Each part has a slot of its own among the animations that play at once.
 * All three are above Hytale's own arm swings and below its emotes.
 */
final class BodyPoser {
    private static final AnimationSlot[] SLOTS =
            {AnimationSlot.ServerAction, AnimationSlot.Face, AnimationSlot.Status};
    private static final int RIGHT_ARM = 0, LEFT_ARM = 1, RIGHT_WRIST = 2;

    /** Long enough to glide from pose to pose, short enough not to trail behind the hand. */
    private static final float BLEND_SECONDS = 0.12f;
    /** Hytale stops the poses when it ends an attack or shows a hurt, so they're sent again this often. */
    private static final long REFRESH_NANOS = 500_000_000L;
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
        long sent;
        long seen;
    }

    private final Map<UUID, Viewer> viewers = new HashMap<>();
    private Map<String, AnimationSet> poses;
    private final int[] now = {-1, -1, -1};
    private long heard;
    private PlayerRef posed;
    private World world;

    /** Adds the poses to the files every game gets when it joins, so this has to run while the server starts. */
    synchronized void register() {
        for (Made file : makeFiles()) CommonAssetRegistry.addCommonAsset("HytaleVR", file);
        poses = makePoses();
    }

    static List<Made> makeFiles() {
        final List<Made> files = new ArrayList<>();
        for (int i = 0; i < ArmPoses.ARMS.size(); i++) {
            files.add(file(ArmPoses.armName(true, i), ArmPoses.armFile(true, i)));
            files.add(file(ArmPoses.armName(false, i), ArmPoses.armFile(false, i)));
        }
        for (int i = 0; i < ArmPoses.WRISTS.size(); i++) files.add(file(ArmPoses.wristName(i), ArmPoses.wristFile(i)));
        return files;
    }

    static Map<String, AnimationSet> makePoses() {
        final Map<String, AnimationSet> made = new HashMap<>();
        for (int i = 0; i < ArmPoses.ARMS.size(); i++) {
            add(made, ArmPoses.armName(true, i));
            add(made, ArmPoses.armName(false, i));
        }
        for (int i = 0; i < ArmPoses.WRISTS.size(); i++) add(made, ArmPoses.wristName(i));
        return made;
    }

    private static Made file(String name, String text) {
        return new Made(ArmPoses.path(name), text.getBytes(StandardCharsets.UTF_8));
    }

    private static void add(Map<String, AnimationSet> poses, String name) {
        poses.put(name, ModelPackets.loop(name, ArmPoses.path(name), BLEND_SECONDS));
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

    /** Poses the player for everyone who sees them. Must run on the player's world thread. */
    synchronized void handle(PlayerRef playerRef, World world, BodyMessage body) {
        final Ref<EntityStore> player = playerRef.getReference();
        if (poses == null || player == null || !player.isValid()) return;
        if (playerRef != posed || world != this.world) viewers.clear();
        posed = playerRef;
        this.world = world;
        heard = System.nanoTime();
        final Store<EntityStore> store = world.getEntityStore().getStore();
        choose(player, store, body);
        show(player, store);
    }

    /** Gives the arms back to Hytale once the mod has gone quiet. Must run on the player's world thread. */
    synchronized void releaseStale() {
        if (!isStale()) return;
        final Ref<EntityStore> player = posed.getReference();
        Arrays.fill(now, -1);
        if (player != null && player.isValid()) show(player, world.getEntityStore().getStore());
        forget();
    }

    /** The world to run {@link #releaseStale} on, or null while there's nothing to release. */
    synchronized World staleWorld() {
        if (!isStale()) return null;
        if (world.isAlive()) return world;
        forget();
        return null;
    }

    private boolean isStale() {
        return posed != null && System.nanoTime() - heard > STALE_NANOS;
    }

    private void forget() {
        viewers.clear();
        posed = null;
        world = null;
    }

    /** Picks the poses nearest to the hands, or none for a hand that isn't tracked. */
    private void choose(Ref<EntityStore> player, Store<EntityStore> store, BodyMessage body) {
        final TransformComponent transform = store.getComponent(player, TransformComponent.getComponentType());
        final Transform look = TargetUtil.getLook(player, store);
        final Vector3d to = look != null ? look.getDirection() : null;
        final double[] serverLook = to != null ? RayMath.normalize(to.x, to.y, to.z) : null;
        final AxisMapping axes = serverLook != null ? HeadCheck.AXES.note(body.look(), serverLook) : null;
        final Vector3d facing =
                transform != null ? new HeadRotation(transform.getRotation()).getDirection() : null;
        final double[] ahead = facing != null ? RayMath.normalize(facing.x, 0, facing.z) : null;
        // A dead body lies as Hytale lays it.
        final boolean dead = store.getComponent(player, DeathComponent.getComponentType()) != null;
        if (axes == null || ahead == null || dead) {
            Arrays.fill(now, -1);
            return;
        }
        final BodyMessage.Hand right = body.right(), left = body.left();
        if (right != null) {
            final double[] palm = ArmPoses.fromShoulder(ArmPoses.toModel(axes.apply(right.palm()), ahead));
            now[RIGHT_ARM] = ArmPoses.nearestArm(palm, now[RIGHT_ARM]);
            now[RIGHT_WRIST] = ArmPoses.nearestWrist(now[RIGHT_ARM],
                    ArmPoses.toModel(axes.apply(right.fingers()), ahead),
                    ArmPoses.toModel(axes.apply(right.thumb()), ahead), now[RIGHT_WRIST]);
        } else {
            now[RIGHT_ARM] = now[RIGHT_WRIST] = -1;
        }
        if (left != null) {
            final double[] fromHead = ArmPoses.toModel(axes.apply(left.palm()), ahead);
            now[LEFT_ARM] = ArmPoses.nearestArm(ArmPoses.fromShoulder(ArmPoses.mirrorPoint(fromHead)), now[LEFT_ARM]);
        } else {
            now[LEFT_ARM] = -1;
        }
    }

    private static String name(int part, int pose) {
        if (pose < 0) return null;
        return part == RIGHT_WRIST ? ArmPoses.wristName(pose) : ArmPoses.armName(part == RIGHT_ARM, pose);
    }

    private void show(Ref<EntityStore> player, Store<EntityStore> store) {
        final NetworkId id = store.getComponent(player, NetworkId.getComponentType());
        final ModelComponent model = store.getComponent(player, ModelComponent.getComponentType());
        if (id == null || model == null) return;
        final EntityScaleComponent scaled = store.getComponent(player, EntityScaleComponent.getComponentType());
        final PlayerSkinComponent skin = store.getComponent(player, PlayerSkinComponent.getComponentType());
        final float scale = scaled != null ? scaled.getScale() : 1;
        final String[] wanted = new String[SLOTS.length];
        for (int part = 0; part < wanted.length; part++) wanted[part] = name(part, now[part]);

        final long time = System.nanoTime();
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
            play(other, viewer, wanted, time);
        }, player, store);
        // Whoever comes back into sight gets Hytale's own model again.
        viewers.values().removeIf(viewer -> viewer.seen != time);
    }

    private static void play(PlayerRef other, Viewer viewer, String[] wanted, long time) {
        final boolean again = time - viewer.sent > REFRESH_NANOS;
        if (again) viewer.sent = time;
        for (int part = 0; part < SLOTS.length; part++) {
            final boolean same = Objects.equals(wanted[part], viewer.playing[part]);
            if (same && (!again || wanted[part] == null)) continue;
            viewer.playing[part] = wanted[part];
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
}
