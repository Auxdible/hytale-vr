package dev.hytalevr.plugin;

import com.hypixel.hytale.component.Ref;
import com.hypixel.hytale.component.Store;
import com.hypixel.hytale.protocol.ItemSoundEvent;
import com.hypixel.hytale.protocol.SoundCategory;
import com.hypixel.hytale.server.core.asset.type.item.config.Item;
import com.hypixel.hytale.server.core.asset.type.itemsound.config.ItemSoundSet;
import com.hypixel.hytale.server.core.asset.type.soundevent.config.SoundEvent;
import com.hypixel.hytale.server.core.entity.ItemUtils;
import com.hypixel.hytale.server.core.event.events.ecs.DropItemEvent;
import com.hypixel.hytale.server.core.inventory.InventoryComponent;
import com.hypixel.hytale.server.core.inventory.InventoryUtils;
import com.hypixel.hytale.server.core.inventory.ItemStack;
import com.hypixel.hytale.server.core.inventory.container.ItemContainer;
import com.hypixel.hytale.server.core.modules.entity.component.PreventInventoryAccess;
import com.hypixel.hytale.server.core.modules.entity.gamemode.GameModeTypes;
import com.hypixel.hytale.server.core.universe.PlayerRef;
import com.hypixel.hytale.server.core.universe.world.SoundUtil;
import com.hypixel.hytale.server.core.universe.world.World;
import com.hypixel.hytale.server.core.universe.world.storage.EntityStore;
import java.util.HashMap;
import java.util.Map;
import java.util.function.Consumer;

/**
 * The player's inventory as a backpack in VR: says what's in it, and moves
 * things about in it as their hands do. Every move goes through the same call
 * as one made in Hytale's own inventory screen, with its rules for stacks,
 * armor and swaps, and Hytale tells the player's game what changed.
 */
final class Backpack {
    /** Hytale's own backpacks, as the pack itself is drawn: a small one, and with the backpack upgrade a big one. */
    private static final String SMALL = "Utility_Leather_Backpack";
    private static final String BIG = "Utility_Leather_Medium_Backpack";

    /** What one mod has been told since it opened the pack. */
    private static final class Told {
        final Object client;
        String shape = "", bag = "";
        final Map<Long, String> slots = new HashMap<>();
        /** The numbers standing for the items' descriptions, which are long and often the same. */
        final Map<String, Integer> looks = new HashMap<>();

        Told(Object client) {
            this.client = client;
        }
    }

    private Told told;

    /** Must run on the player's world thread. client: who asks. Answers through send, a line at a time. */
    synchronized void handle(Object client, PlayerRef playerRef, World world, PackMessage message, Consumer<String> send) {
        if (message.step() == PackMessage.Step.SHUT) {
            told = null;
            return;
        }
        final Ref<EntityStore> player = playerRef.getReference();
        if (player == null || !player.isValid()) return;
        final Store<EntityStore> store = world.getEntityStore().getStore();
        if (store.getArchetype(player).contains(PreventInventoryAccess.getComponentType())) {
            told = null;
            send.accept("PACK none");
            return;
        }
        if (message.step() == PackMessage.Step.OPEN) {
            told = new Told(client);
            send.accept("PACK open " + message.id());  // the numbers before this are of the last time
        }
        if (told == null || told.client != client) return;
        final String result = switch (message.step()) {
            case MOVE -> move(playerRef, world, player, store, message);
            case DROP -> drop(player, store, message);
            default -> null;
        };
        tell(playerRef, player, store, send);
        // After what changed, so the mod can stop showing its own guess.
        if (result != null) send.accept("PACK done " + message.id() + " " + result);
    }

    private static ItemContainer section(int section, Ref<EntityStore> player, Store<EntityStore> store) {
        return InventoryUtils.getSectionById(player, section, store);
    }

    private static int capacity(int section, Ref<EntityStore> player, Store<EntityStore> store) {
        final ItemContainer container = section(section, player, store);
        return container != null ? container.getCapacity() : 0;
    }

    private void tell(PlayerRef playerRef, Ref<EntityStore> player, Store<EntityStore> store, Consumer<String> send) {
        final int upgrade = capacity(PackMessage.BACKPACK, player, store);
        final Item pack = Item.getAssetMap().getAsset(upgrade > 0 ? BIG : SMALL);
        final String bag = pack != null ? HeldItems.describeLoose(pack) : "";
        if (!bag.equals(told.bag)) send.accept("PACK bag " + bag);
        told.bag = bag;
        final InventoryComponent.Hotbar hotbar =
                store.getComponent(player, InventoryComponent.Hotbar.getComponentType());
        final StringBuilder shape = new StringBuilder("PACK shape");
        for (int section : PackMessage.SECTIONS) shape.append(' ').append(capacity(section, player, store));
        shape.append(' ').append(hotbar != null ? hotbar.getActiveSlot() : -1);
        if (!shape.toString().equals(told.shape)) send.accept(shape.toString());
        told.shape = shape.toString();
        for (int section : PackMessage.SECTIONS) {
            final ItemContainer container = section(section, player, store);
            if (container == null) continue;
            for (short slot = 0; slot < container.getCapacity(); slot++) {
                final String line = describe(playerRef, container.getItemStack(slot), section, slot, send);
                final String before = told.slots.put((long) section << 32 | slot, line);
                if (!line.equals(before)) send.accept(line);
            }
        }
    }

    private String describe(PlayerRef playerRef, ItemStack stack, int section, int slot, Consumer<String> send) {
        if (ItemStack.isEmpty(stack) || stack.getItem() == null) return PackMessage.slotLine(section, slot, 0, 0, 0, 0, "");
        final Item item = stack.getItem();
        String name = PackMessage.plainName(OffHand.name(stack, playerRef));
        if (name.isEmpty()) name = PackMessage.plainName(OffHandLine.nameFromId(item.getId()));
        return PackMessage.slotLine(section, slot, keyOf(item, send), stack.getQuantity(), item.getMaxStack(),
                stack.isUnbreakable() ? -1 : PackMessage.wear(stack.getDurability(), stack.getMaxDurability()), name);
    }

    /** The number for what an item looks like; a new one is sent first. */
    private int keyOf(Item item, Consumer<String> send) {
        final String look = HeldItems.describeLoose(item);
        final Integer known = told.looks.get(look);
        if (known != null) return known;
        final int key = told.looks.size() + 1;
        told.looks.put(look, key);
        send.accept("PACK look " + key + " " + look);
        return key;
    }

    /** What's in the slot a message is about, if it's still what the mod saw there. */
    private ItemStack expected(ItemContainer from, PackMessage message) {
        if (from == null || message.slot() >= from.getCapacity()) return null;
        final ItemStack stack = from.getItemStack((short) message.slot());
        if (ItemStack.isEmpty(stack) || stack.getItem() == null) return null;
        final Integer key = told.looks.get(HeldItems.describeLoose(stack.getItem()));
        return key != null && key == message.key() ? stack : null;
    }

    private String move(PlayerRef playerRef, World world, Ref<EntityStore> player, Store<EntityStore> store,
                        PackMessage message) {
        final ItemContainer from = section(message.section(), player, store);
        final ItemContainer to = section(message.toSection(), player, store);
        final ItemStack stack = expected(from, message);
        if (stack == null || to == null || message.toSlot() >= to.getCapacity()) return "gone";
        if (message.section() == message.toSection() && message.slot() == message.toSlot()) return "no";
        final ItemStack there = to.getItemStack((short) message.toSlot());
        InventoryUtils.moveItem(player, message.section(), message.slot(), Math.min(message.count(), stack.getQuantity()),
                message.toSection(), message.toSlot(), store);
        final boolean moved = !same(stack, from.getItemStack((short) message.slot()))
                || !same(there, to.getItemStack((short) message.toSlot()));
        // Hytale puts one weapon away before another comes into the hand, and moves them after that.
        if (!moved) return inHand(message, player, store) ? "later" : "no";
        // As in Hytale's own inventory, something put in an off hand slot is taken out.
        if (message.toSection() == PackMessage.UTILITY && message.section() != PackMessage.UTILITY)
            OffHand.select(playerRef, world, message.toSlot());
        play(stack.getItem(), player, store);
        return "yes";
    }

    private static boolean same(ItemStack a, ItemStack b) {
        return ItemStack.isEmpty(a) ? ItemStack.isEmpty(b) : a.equals(b);
    }

    private static boolean inHand(PackMessage message, Ref<EntityStore> player, Store<EntityStore> store) {
        final InventoryComponent.Hotbar hotbar =
                store.getComponent(player, InventoryComponent.Hotbar.getComponentType());
        if (hotbar == null) return false;
        final int active = hotbar.getActiveSlot();
        return message.section() == PackMessage.HOTBAR && message.slot() == active
                || message.toSection() == PackMessage.HOTBAR && message.toSlot() == active;
    }

    /** Throws something out, as Hytale does with what's dragged out of its inventory. */
    private String drop(Ref<EntityStore> player, Store<EntityStore> store, PackMessage message) {
        if (expected(section(message.section(), player, store), message) == null) return "gone";
        final DropItemEvent.PlayerRequest asked =
                new DropItemEvent.PlayerRequest(message.section(), (short) message.slot());
        asked.setCancelled(GameModeTypes.preventsItemDrops(player, store));
        store.invoke(player, asked);
        if (asked.isCancelled()) return "no";
        final ItemContainer from = section(asked.getInventorySectionId(), player, store);
        if (from == null) return "no";
        final ItemStack there = from.getItemStack(asked.getSlotId());
        if (ItemStack.isEmpty(there)) return "gone";
        final ItemStack out = from.removeItemStackFromSlot(asked.getSlotId(),
                Math.min(message.count(), there.getQuantity())).getOutput();
        if (ItemStack.isEmpty(out)) return "no";
        ItemUtils.throwItem(player, out, 6.0F, store);
        SoundUtil.playSoundEvent2d(player, SoundEvent.getAssetMap().getIndex("SFX_Player_Drop_Item"), SoundCategory.UI,
                store);
        return "yes";
    }

    /** The item's own sound for being put down, only for the player. */
    private static void play(Item item, Ref<EntityStore> player, Store<EntityStore> store) {
        final ItemSoundSet sounds = ItemSoundSet.getAssetMap().getAsset(item.getItemSoundSetIndex());
        final String name = sounds != null ? sounds.getSoundEventIds().get(ItemSoundEvent.Drop) : null;
        final int index = name != null ? SoundEvent.getAssetMap().getIndex(name) : 0;
        if (index != 0) SoundUtil.playSoundEvent2d(player, index, SoundCategory.UI, store);
    }
}
