package dev.hytalevr.plugin;

import com.hypixel.hytale.component.Ref;
import com.hypixel.hytale.component.Store;
import com.hypixel.hytale.protocol.ChargingInteraction;
import com.hypixel.hytale.protocol.GameMode;
import com.hypixel.hytale.protocol.InteractionType;
import com.hypixel.hytale.protocol.ModifyInventoryInteraction;
import com.hypixel.hytale.server.core.asset.type.item.config.Item;
import com.hypixel.hytale.server.core.inventory.InventoryComponent;
import com.hypixel.hytale.server.core.inventory.ItemStack;
import com.hypixel.hytale.server.core.inventory.container.ItemContainer;
import com.hypixel.hytale.server.core.modules.entitystats.EntityStatMap;
import com.hypixel.hytale.server.core.modules.entitystats.EntityStatValue;
import com.hypixel.hytale.server.core.modules.entitystats.asset.DefaultEntityStatTypes;
import com.hypixel.hytale.server.core.modules.interaction.interaction.config.Interaction;
import com.hypixel.hytale.server.core.modules.interaction.interaction.config.RootInteraction;
import com.hypixel.hytale.server.core.universe.world.storage.EntityStore;
import java.lang.reflect.Field;
import java.util.Collections;
import java.util.Map;
import java.util.WeakHashMap;

/** How many shots the held bow, crossbow or gun has left. */
final class Ammo {
    /** What Hytale's bows and crossbows shoot. */
    static final String ARROW = "Weapon_Arrow_Crude";

    private Ammo() {}

    /** What each gun takes from the bag for a shot, "" for nothing. Looked up once per gun. */
    private static final Map<Item, String> TAKES = Collections.synchronizedMap(new WeakHashMap<>());

    /** Whether a bow's shots use up arrows whatever the game mode. Looked up once per bow. */
    private static final Map<Item, Boolean> ALWAYS_TAKES = Collections.synchronizedMap(new WeakHashMap<>());

    /** HeldKinds.ammoFlag for the held weapon, or "" when it can't be told. Must run on the player's world thread. */
    static String flag(Ref<EntityStore> player, Store<EntityStore> store, Item item, String kind, boolean creative) {
        try {
            float loaded = 0, max = 0;
            // Drawing a bow puts its arrow in the same stat for a moment; only what's left in the bag matters there.
            if (!kind.equals("bow")) {
                final EntityStatMap stats = store.getComponent(player, EntityStatMap.getComponentType());
                final EntityStatValue ammo = stats != null ? stats.get(DefaultEntityStatTypes.getAmmo()) : null;
                if (ammo != null) {
                    loaded = ammo.get();
                    max = ammo.getMax();
                }
            }
            final String takes = kind.equals("gun") ? TAKES.computeIfAbsent(item, Ammo::takenPerShot) : ARROW;
            // Some of Hytale's test bows take a real arrow in Creative too, and don't shoot without one.
            final boolean endless = creative && !(kind.equals("bow") && ALWAYS_TAKES.computeIfAbsent(item, Ammo::alwaysTakes));
            return HeldKinds.ammoFlag(loaded, max, takes.isEmpty() ? -1 : carried(player, store, takes), endless);
        } catch (RuntimeException | LinkageError e) {
            return "";  // Only the count needs it, so the rest still goes out without.
        }
    }

    /** The item a gun's trigger takes from the bag, as Hytale's rifles and handgun do, or "". */
    private static String takenPerShot(Item item) {
        final String rootId = item.getInteractions().get(InteractionType.Primary);
        final RootInteraction root = rootId != null ? RootInteraction.getAssetMap().getAsset(rootId) : null;
        if (root == null || root.getInteractionIds() == null) return "";
        for (String id : root.getInteractionIds()) {
            final Interaction interaction = Interaction.getAssetMap().getAsset(id);
            if (interaction != null && interaction.toPacket() instanceof ModifyInventoryInteraction change
                    && change.itemToRemove != null && change.itemToRemove.itemId != null)
                return change.itemToRemove.itemId;
        }
        return "";
    }

    /** Whether the bow's shot, or what its draw leads to, takes an item without asking for Adventure mode. */
    private static boolean alwaysTakes(Item item) {
        final String rootId = item.getInteractions().get(InteractionType.Primary);
        final RootInteraction root = rootId != null ? RootInteraction.getAssetMap().getAsset(rootId) : null;
        if (root == null || root.getInteractionIds() == null) return false;
        for (String id : root.getInteractionIds()) {
            final Interaction first = Interaction.getAssetMap().getAsset(id);
            if (first == null) continue;
            if (takesInCreative(first)) return true;
            if (!(first.toPacket() instanceof ChargingInteraction draw) || draw.chargedNext == null) continue;
            for (int shot : draw.chargedNext.values()) {
                final Interaction next = shot >= 0 ? Interaction.getAssetMap().getAsset(shot) : null;
                if (next != null && takesInCreative(next)) return true;
            }
        }
        return false;
    }

    private static boolean takesInCreative(Interaction interaction) {
        if (!(interaction.toPacket() instanceof ModifyInventoryInteraction change) || change.itemToRemove == null) return false;
        try {
            // Hytale leaves the mode out of the packet and has no other way to ask for it.
            final Field mode = interaction.getClass().getDeclaredField("requiredGameMode");
            mode.setAccessible(true);
            return mode.get(interaction) != GameMode.Adventure;
        } catch (ReflectiveOperationException e) {
            return false;  // as for most bows
        }
    }

    private static int carried(Ref<EntityStore> player, Store<EntityStore> store, String itemId) {
        int count = 0;
        for (var type : InventoryComponent.HOTBAR_STORAGE_BACKPACK) {
            final InventoryComponent part = store.getComponent(player, type);
            final ItemContainer container = part != null ? part.getInventory() : null;
            if (container == null) continue;
            for (short slot = 0; slot < container.getCapacity(); ++slot) {
                final ItemStack stack = container.getItemStack(slot);
                if (!ItemStack.isEmpty(stack) && itemId.equals(stack.getItemId())) count += stack.getQuantity();
            }
        }
        return count;
    }
}
