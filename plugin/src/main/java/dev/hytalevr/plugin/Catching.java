package dev.hytalevr.plugin;

import com.hypixel.hytale.component.Component;
import com.hypixel.hytale.component.ComponentType;
import com.hypixel.hytale.component.Ref;
import com.hypixel.hytale.component.RemoveReason;
import com.hypixel.hytale.component.Store;
import com.hypixel.hytale.math.vector.Transform;
import com.hypixel.hytale.server.core.asset.type.item.config.Item;
import com.hypixel.hytale.server.core.entity.UUIDComponent;
import com.hypixel.hytale.server.core.entity.entities.ProjectileComponent;
import com.hypixel.hytale.server.core.inventory.InventoryComponent;
import com.hypixel.hytale.server.core.inventory.ItemStack;
import com.hypixel.hytale.server.core.modules.entity.component.ModelComponent;
import com.hypixel.hytale.server.core.modules.entity.component.TransformComponent;
import com.hypixel.hytale.server.core.modules.projectile.component.Projectile;
import com.hypixel.hytale.server.core.modules.projectile.config.StandardPhysicsProvider;
import com.hypixel.hytale.server.core.universe.PlayerRef;
import com.hypixel.hytale.server.core.universe.world.World;
import com.hypixel.hytale.server.core.universe.world.storage.EntityStore;
import com.hypixel.hytale.server.core.util.TargetUtil;
import java.util.UUID;
import org.joml.Vector3d;

/**
 * Grabs a spear, a bomb or anything else thrown out of the air: it goes into
 * the hand if that's empty, else into the bag. Must run on the player's world thread.
 */
final class Catching {
    /** How close to the palm it has to pass, blocks. */
    static final double REACH = 0.75;
    /** How far back and ahead on its way counts, seconds: what you saw is a little old. */
    static final double BEHIND = 0.03, AHEAD = 0.06;
    /** Slower than this it isn't flying, blocks a second. */
    static final double SLOWEST = 2.0;

    /** What the hand is closest to so far. */
    private static final class Nearest {
        Ref<EntityStore> ref;
        String item;
        double distance = REACH;
    }

    private Catching() {}

    /** Returns "caught hand|bag itemId", "none" or an error word. */
    static String handle(PlayerRef playerRef, World world, CatchMessage message) {
        final Ref<EntityStore> player = playerRef.getReference();
        if (player == null || !player.isValid()) return "noplayer";
        final Store<EntityStore> store = world.getEntityStore().getStore();
        final Transform look = TargetUtil.getLook(player, store);
        if (look == null) return "nolook";
        final Vector3d eye = look.getPosition(), facing = look.getDirection();
        final AxisMapping mapping = SwingHandler.axes(playerRef, message.look(), RayMath.normalize(facing.x, facing.y, facing.z));
        final UUIDComponent id = store.getComponent(player, UUIDComponent.getComponentType());
        if (mapping == null || id == null) return "axes";
        final double[] offset = mapping.apply(message.palm());
        final Vector3d palm = new Vector3d(eye.x + offset[0], eye.y + offset[1], eye.z + offset[2]);

        final Nearest nearest = new Nearest();
        look(store, ProjectileComponent.getComponentType(), palm, eye, id.getUuid(), nearest);
        look(store, Projectile.getComponentType(), palm, eye, id.getUuid(), nearest);
        if (nearest.ref == null) return "none";
        final ItemStack caught = new ItemStack(nearest.item, 1);
        final String where = put(player, store, caught);
        if (where == null) return "full";
        store.removeEntity(nearest.ref, RemoveReason.REMOVE);
        return "caught " + where + " " + nearest.item;
    }

    private static <T extends Component<EntityStore>> void look(Store<EntityStore> store,
            ComponentType<EntityStore, T> kind, Vector3d palm, Vector3d eye, UUID self, Nearest nearest) {
        store.forEachChunk(kind, (chunk, commands) -> {
            for (int i = 0; i < chunk.size(); i++) {
                final TransformComponent transform = chunk.getComponent(i, TransformComponent.getComponentType());
                if (transform == null) continue;
                final Vector3d velocity;
                final UUID thrower;
                final String name;
                final ProjectileComponent old = chunk.getComponent(i, ProjectileComponent.getComponentType());
                if (old != null) {
                    velocity = old.getSimplePhysicsProvider().getVelocity();
                    thrower = old.getCreatorUuid();
                    name = old.getProjectileAssetName();
                } else {
                    final StandardPhysicsProvider physics =
                            chunk.getComponent(i, StandardPhysicsProvider.getComponentType());
                    final ModelComponent model = chunk.getComponent(i, ModelComponent.getComponentType());
                    if (physics == null || model == null || model.getModel() == null) continue;
                    velocity = physics.getVelocity();
                    thrower = physics.getCreatorUuid();
                    name = model.getModel().getModelAssetId();
                }
                final Vector3d at = transform.getPosition();
                if (velocity == null || velocity.length() < SLOWEST) continue;
                // What you've just thrown is still by your hand; only what comes back is to catch.
                final double homeward = velocity.x * (eye.x - at.x) + velocity.y * (eye.y - at.y)
                        + velocity.z * (eye.z - at.z);
                if (self.equals(thrower) && homeward <= 0) continue;
                final double distance = RayMath.passes(new double[] {at.x, at.y, at.z},
                        new double[] {velocity.x, velocity.y, velocity.z}, new double[] {palm.x, palm.y, palm.z}, BEHIND, AHEAD);
                if (distance >= nearest.distance) continue;
                final String item = ThrownNames.itemOf(name, wanted -> Item.getAssetMap().getAsset(wanted) != null);
                if (item == null) continue;
                nearest.ref = chunk.getReferenceTo(i);
                nearest.item = item;
                nearest.distance = distance;
            }
        });
    }

    /** Puts it in the empty hand ("hand"), else in the bag ("bag"); null when there's no room. */
    private static String put(Ref<EntityStore> player, Store<EntityStore> store, ItemStack caught) {
        final InventoryComponent.Hotbar hotbar =
                store.getComponent(player, InventoryComponent.Hotbar.getComponentType());
        if (hotbar != null && hotbar.getActiveSlot() >= 0
                && ItemStack.isEmpty(hotbar.getInventory().getItemStack(hotbar.getActiveSlot()))
                && hotbar.getInventory().setItemStackForSlot(hotbar.getActiveSlot(), caught).succeeded()) return "hand";
        final var bag = InventoryComponent.getCombined(store, player, InventoryComponent.HOTBAR_STORAGE_BACKPACK);
        return bag.canAddItemStack(caught) && bag.addItemStack(caught).succeeded() ? "bag" : null;
    }
}
