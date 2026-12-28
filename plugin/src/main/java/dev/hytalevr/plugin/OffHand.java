package dev.hytalevr.plugin;

import com.hypixel.hytale.component.Ref;
import com.hypixel.hytale.component.Store;
import com.hypixel.hytale.protocol.packets.inventory.SetActiveSlot;
import com.hypixel.hytale.server.core.event.events.ecs.InventoryActiveSlotRequestEvent;
import com.hypixel.hytale.server.core.inventory.InventoryComponent;
import com.hypixel.hytale.server.core.inventory.ItemStack;
import com.hypixel.hytale.server.core.inventory.container.ItemContainer;
import com.hypixel.hytale.server.core.modules.entity.component.PreventInventoryAccess;
import com.hypixel.hytale.server.core.modules.i18n.I18nModule;
import com.hypixel.hytale.server.core.universe.PlayerRef;
import com.hypixel.hytale.server.core.universe.world.World;
import com.hypixel.hytale.server.core.universe.world.storage.EntityStore;
import java.util.ArrayList;
import java.util.List;

/** Hytale's utility slots, for the VR mod's off hand, and its hotbar. Everything here must run on the player's world thread. */
final class OffHand {
    /** How many slots of the hotbar the mod shows; the off hand's item comes after them. */
    static final int HOTBAR_SLOTS = 9;

    private OffHand() {}

    /** What's in the slots, or null for a player without them. */
    static String describe(PlayerRef playerRef, Ref<EntityStore> player, Store<EntityStore> store) {
        final InventoryComponent.Utility utility =
                store.getComponent(player, InventoryComponent.Utility.getComponentType());
        if (utility == null) return null;
        final ItemContainer slots = utility.getInventory();
        if (slots.getCapacity() <= 0) return null;
        final List<String> names = new ArrayList<>();
        for (short slot = 0; slot < slots.getCapacity(); slot++) names.add(name(slots.getItemStack(slot), playerRef));
        return OffHandLine.format(utility.getActiveSlot(),
                SwingHandler.leavesOffHandFree(SwingHandler.heldItem(player, store)), names);
    }

    /** What's in the hotbar, which the mod hangs on the player's body, or null for a player without one. */
    static String describeHotbar(PlayerRef playerRef, Ref<EntityStore> player, Store<EntityStore> store) {
        final InventoryComponent.Hotbar hotbar =
                store.getComponent(player, InventoryComponent.Hotbar.getComponentType());
        if (hotbar == null) return null;
        final ItemContainer slots = hotbar.getInventory();
        if (slots.getCapacity() <= 0) return null;
        final List<String> kinds = new ArrayList<>();
        final List<String> names = new ArrayList<>();
        for (short slot = 0; slot < slots.getCapacity(); slot++) {
            final ItemStack stack = slots.getItemStack(slot);
            final String name = name(stack, playerRef);
            kinds.add(name.isEmpty() ? "" : SwingHandler.heldKind(stack));
            names.add(name);
        }
        return OffHandLine.hotbar(hotbar.getActiveSlot(), kinds, names);
    }

    /** How many of what's in the hotbar and the off hand there are, and how worn, or null for a player without a hotbar. */
    static String describeStacks(Ref<EntityStore> player, Store<EntityStore> store) {
        final InventoryComponent.Hotbar hotbar =
                store.getComponent(player, InventoryComponent.Hotbar.getComponentType());
        if (hotbar == null) return null;
        final InventoryComponent.Utility utility =
                store.getComponent(player, InventoryComponent.Utility.getComponentType());
        final ItemContainer slots = hotbar.getInventory();
        final int[] counts = new int[HOTBAR_SLOTS + 1];
        final int[] wear = new int[HOTBAR_SLOTS + 1];
        for (short slot = 0; slot <= HOTBAR_SLOTS; slot++) {
            final ItemStack stack = slot == HOTBAR_SLOTS ? utility != null ? utility.getActiveItem() : null
                    : slot < slots.getCapacity() ? slots.getItemStack(slot) : null;
            if (ItemStack.isEmpty(stack)) continue;
            counts[slot] = stack.getQuantity();
            wear[slot] = stack.isUnbreakable() ? -1 : PackMessage.wear(stack.getDurability(), stack.getMaxDurability());
        }
        return OffHandLine.stacks(counts, wear);
    }

    /** An item's name in the player's language, or "" for no item. */
    static String name(ItemStack stack, PlayerRef playerRef) {
        if (ItemStack.isEmpty(stack) || stack.getItem() == null) return "";
        final String key = stack.getItem().getTranslationKey();
        final I18nModule words = I18nModule.get();
        final String name = words == null || key == null ? null : words.getMessage(playerRef.getLanguage(), key);
        return name == null || name.isBlank() || name.equals(key)
                ? OffHandLine.nameFromId(stack.getItem().getId()) : name;
    }

    /** Takes out what's in a slot (-1 for nothing), as Hytale does when its own item wheel asks for it. */
    static void select(PlayerRef playerRef, World world, int wanted) {
        final Ref<EntityStore> player = playerRef.getReference();
        if (player == null || !player.isValid()) return;
        final Store<EntityStore> store = world.getEntityStore().getStore();
        final InventoryComponent.Utility utility =
                store.getComponent(player, InventoryComponent.Utility.getComponentType());
        if (utility == null || wanted < -1 || wanted >= utility.getInventory().getCapacity()) return;
        if (store.getArchetype(player).contains(PreventInventoryAccess.getComponentType())) return;
        final byte before = utility.getActiveSlot();
        if (wanted == before) return;
        final InventoryActiveSlotRequestEvent asked =
                new InventoryActiveSlotRequestEvent(utility.getSectionId(), before, (byte) wanted, true);
        store.invoke(player, asked);
        final byte slot = asked.getNewSlot();
        if (asked.isCancelled() || slot == before) return;
        utility.setActiveSlot(slot, player, store);
        // The game didn't pick it itself, so it has to be told.
        playerRef.getPacketHandler().writeNoCache(new SetActiveSlot(utility.getSectionId(), slot));
    }
}
