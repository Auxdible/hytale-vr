package dev.hytalevr.plugin;

import com.hypixel.hytale.builtin.mounts.MountedComponent;
import com.hypixel.hytale.builtin.mounts.vehicle.BoatComponent;
import com.hypixel.hytale.component.Ref;
import com.hypixel.hytale.component.Store;
import com.hypixel.hytale.protocol.Animation;
import com.hypixel.hytale.protocol.AnimationSet;
import com.hypixel.hytale.protocol.ComponentUpdate;
import com.hypixel.hytale.protocol.EntityUpdate;
import com.hypixel.hytale.protocol.Model;
import com.hypixel.hytale.protocol.ModelUpdate;
import com.hypixel.hytale.protocol.Rangef;
import com.hypixel.hytale.protocol.SoundCategory;
import com.hypixel.hytale.protocol.packets.entities.EntityUpdates;
import com.hypixel.hytale.server.core.asset.common.CommonAssetRegistry;
import com.hypixel.hytale.server.core.asset.type.particle.config.ParticleSystem;
import com.hypixel.hytale.server.core.asset.type.soundevent.config.SoundEvent;
import com.hypixel.hytale.server.core.modules.entity.component.EntityScaleComponent;
import com.hypixel.hytale.server.core.modules.entity.component.HeadRotation;
import com.hypixel.hytale.server.core.modules.entity.component.ModelComponent;
import com.hypixel.hytale.server.core.modules.entity.component.TransformComponent;
import com.hypixel.hytale.server.core.modules.entity.tracker.NetworkId;
import com.hypixel.hytale.server.core.universe.PlayerRef;
import com.hypixel.hytale.server.core.universe.world.ParticleUtil;
import com.hypixel.hytale.server.core.universe.world.SoundUtil;
import com.hypixel.hytale.server.core.universe.world.World;
import com.hypixel.hytale.server.core.universe.world.storage.EntityStore;
import java.nio.charset.StandardCharsets;
import java.util.HashMap;
import java.util.Map;
import org.joml.Vector3d;

/**
 * The oars of the boat a VR player rows. The mod draws them in their hands, so
 * their own game gets the boat with animations that hide Hytale's; everyone
 * else keeps seeing Hytale's oars row.
 */
final class BoatOars {
    private static final String STILL = "HytaleVR/Boat_Without_Oars.blockyanim";
    private static final String PADDLE = "SFX_Boat_Paddle", DROPS = "Water_Can_Splash";
    private static final String[] OARS = {
            "Oar_L", "Oar_Shaft_Left--C1", "Oar_Paddle_Left--C2", "Oar_Shaft_Left--C3", "Oar_Paddle_Left--C4",
            "Oar_R", "Oar_Shaft_Right--C1", "Oar_Paddle_Right--C2", "Oar_Paddle_Right--C3", "Oar_Shaft_Right--C4"};

    private boolean registered;
    /** The boat this player's game shows without oars. */
    private PlayerRef viewer;
    private Ref<EntityStore> hidden;
    private ModelComponent hiddenModel;

    /** Adds the animation to the files every game gets when it joins, so this has to run while the server starts. */
    synchronized void register() {
        CommonAssetRegistry.addCommonAsset("HytaleVR", new BodyPoser.Made(STILL, still().getBytes(StandardCharsets.UTF_8)));
        registered = true;
    }

    /** The boat bobbing on the water, its oars not there. */
    static String still() {
        final StringBuilder nodes = new StringBuilder("\"Base\":{\"position\":[" + bob(0, 0) + "," + bob(60, 0.4) + "],"
                + "\"orientation\":[],\"shapeStretch\":[],\"shapeVisible\":[],\"shapeUvOffset\":[]}");
        for (String oar : OARS)
            nodes.append(",\"").append(oar).append("\":{\"position\":[],\"orientation\":[],\"shapeStretch\":[],"
                    + "\"shapeVisible\":[{\"time\":0,\"delta\":false,\"interpolationType\":\"linear\"}],\"shapeUvOffset\":[]}");
        return "{\"formatVersion\":1,\"duration\":120,\"holdLastKeyframe\":false,\"nodeAnimations\":{" + nodes + "}}";
    }

    private static String bob(int time, double up) {
        return "{\"time\":" + time + ",\"delta\":{\"x\":0,\"y\":" + up + ",\"z\":0},\"interpolationType\":\"smooth\"}";
    }

    /** The boat a player is in, or null. */
    static Ref<EntityStore> boatOf(MountedComponent mounted, Store<EntityStore> store) {
        final Ref<EntityStore> on = mounted != null ? mounted.getMountedToEntity() : null;
        if (on == null || !on.isValid() || store.getComponent(on, BoatComponent.getComponentType()) == null) return null;
        return on;
    }

    /** Must run on the player's world thread. Returns whether their game now shows its boat without oars. */
    synchronized String handle(PlayerRef playerRef, World world, RowMessage row) {
        final Store<EntityStore> store = world.getEntityStore().getStore();
        final Ref<EntityStore> player = playerRef.getReference();
        final MountedComponent mounted = player != null && player.isValid()
                ? store.getComponent(player, MountedComponent.getComponentType()) : null;
        final Ref<EntityStore> boat = boatOf(mounted, store);
        final boolean rows = boat != null && !mounted.isPassenger();
        if (row.kind() == RowMessage.Kind.SPLASH) {
            if (rows) splash(boat, store, row);
        } else if (rows && row.kind() == RowMessage.Kind.OWN && registered) {
            hide(playerRef, boat, store);
        } else {
            show(store);
        }
        return hidden != null ? "hidden" : "shown";
    }

    private void hide(PlayerRef playerRef, Ref<EntityStore> boat, Store<EntityStore> store) {
        final ModelComponent own = store.getComponent(boat, ModelComponent.getComponentType());
        // Sent once: a model sent again starts over.
        if (own == null || (hidden == boat && hiddenModel == own && viewer == playerRef)) return;
        show(store);
        // The packet is shared with Hytale, so change a copy.
        final Model model = new Model(own.getModel().toPacket());
        final Animation still = new Animation(STILL, 1, 0.1f, true, 1, null, 0, 0);
        final Map<String, AnimationSet> sets = new HashMap<>();
        if (model.animationSets != null)
            for (String name : model.animationSets.keySet())
                sets.put(name, new AnimationSet(name, new Animation[] {still}, new Rangef(2, 10)));
        model.animationSets = sets;
        // Hidden blades don't splash. SPLASH does it where ours are.
        model.blockCollisionEffects = null;
        if (!send(playerRef, boat, model, store)) return;
        viewer = playerRef;
        hidden = boat;
        hiddenModel = own;
    }

    /** Gives the boat its own oars back. */
    private void show(Store<EntityStore> store) {
        final Ref<EntityStore> boat = hidden;
        final PlayerRef to = viewer;
        hidden = null;
        hiddenModel = null;
        viewer = null;
        if (boat == null || !boat.isValid() || boat.getStore() != store) return;
        final ModelComponent own = store.getComponent(boat, ModelComponent.getComponentType());
        if (own != null) send(to, boat, own.getModel().toPacket(), store);
    }

    private static boolean send(PlayerRef to, Ref<EntityStore> boat, Model model, Store<EntityStore> store) {
        final NetworkId id = store.getComponent(boat, NetworkId.getComponentType());
        if (id == null) return false;
        final EntityScaleComponent scaled = store.getComponent(boat, EntityScaleComponent.getComponentType());
        final ComponentUpdate[] update = {new ModelUpdate(model, scaled != null ? scaled.getScale() : 1)};
        to.getPacketHandler().writeNoCache(
                new EntityUpdates(null, new EntityUpdate[] {new EntityUpdate(id.getId(), null, update)}));
        return true;
    }

    private static void splash(Ref<EntityStore> boat, Store<EntityStore> store, RowMessage row) {
        final TransformComponent transform = store.getComponent(boat, TransformComponent.getComponentType());
        if (transform == null) return;
        final Vector3d facing = new HeadRotation(transform.getRotation()).getDirection();
        final double[] ahead = RayMath.normalize(facing.x, 0, facing.z);
        if (ahead == null) return;
        final double[] blade = row.blade(ahead);
        final Vector3d at = new Vector3d(transform.getPosition()).add(blade[0], blade[1], blade[2]);
        final int sound = SoundEvent.getAssetMap().getIndexOrDefault(PADDLE, 0);
        if (sound > 0) SoundUtil.playSoundEvent3d(sound, SoundCategory.SFX, at.x, at.y, at.z, store);
        if (row.strength() > 0.4 && ParticleSystem.getAssetMap().getAsset(DROPS) != null)
            ParticleUtil.spawnParticleEffect(DROPS, at, store);
    }
}
