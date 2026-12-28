package dev.hytalevr.plugin;

import com.hypixel.hytale.builtin.crafting.CraftingPlugin;
import com.hypixel.hytale.builtin.crafting.component.BenchBlock;
import com.hypixel.hytale.builtin.crafting.component.CraftingManager;
import com.hypixel.hytale.builtin.crafting.component.ProcessingBenchBlock;
import com.hypixel.hytale.component.Ref;
import com.hypixel.hytale.component.Store;
import com.hypixel.hytale.protocol.ItemSoundEvent;
import com.hypixel.hytale.server.core.asset.type.blocktype.config.bench.ProcessingBench;
import com.hypixel.hytale.server.core.asset.type.item.config.CraftingRecipe;
import com.hypixel.hytale.server.core.inventory.InventoryComponent;
import com.hypixel.hytale.server.core.inventory.ItemStack;
import com.hypixel.hytale.server.core.inventory.MaterialQuantity;
import com.hypixel.hytale.server.core.inventory.container.ItemContainer;
import com.hypixel.hytale.server.core.modules.block.BlockModule;
import com.hypixel.hytale.server.core.universe.PlayerRef;
import com.hypixel.hytale.server.core.universe.world.SoundUtil;
import com.hypixel.hytale.server.core.universe.world.World;
import com.hypixel.hytale.server.core.universe.world.storage.EntityStore;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.function.Consumer;

/**
 * A bench that works by itself, a furnace or campfire for one, filled and emptied
 * by hand. What's in it and what you have for it are each a stack with a key:
 * where it is, times {@link #EACH}, and its slot there. Hytale's own bench does the
 * work, and its slots decide what goes in.
 */
final class BenchLoad {
    static final int IN = 0, FUEL = 1, OUT = 2, YOURS = 3, YOUR_FUEL = 4;
    static final int EACH = 1000;
    /** How long between looks at what changed by itself, in nanoseconds. */
    private static final long BETWEEN = 500_000_000L;

    private final World world;
    private HandBench site;
    /** What the player was last shown under each key, and all of it. */
    private final Map<Integer, String> shown = new HashMap<>();
    private String said = "";
    private long saidAt;

    BenchLoad(World world, HandBench site) {
        this.world = world;
        this.site = site;
    }

    /** The same bench again; its block changes as it starts and stops. */
    void at(HandBench site) {
        this.site = site;
    }

    /** Whether something belongs in this bench, to be worked on or to burn. */
    static boolean goesIn(HandBench site, ItemStack held) {
        return !ItemStack.isEmpty(held) && (CraftingPlugin.isValidCraftingMaterialForBench(site.bench(), held) || burns(site, held));
    }

    private static boolean burns(HandBench site, ItemStack stack) {
        if (!(site.bench() instanceof ProcessingBench bench) || bench.getFuel() == null) return false;
        for (ProcessingBench.ProcessingSlot slot : bench.getFuel())
            if (slot.getResourceTypeId() != null
                    && ItemContainer.getMatchingResourceType(stack.getItem(), slot.getResourceTypeId()) != null) return true;
        return false;
    }

    private ProcessingBenchBlock block() {
        final ProcessingBenchBlock block =
                BlockModule.getComponent(ProcessingBenchBlock.getComponentType(), world, site.x(), site.y(), site.z());
        return block == null || block.getInputContainer() == null || block.getFuelContainer() == null
                || block.getOutputContainer() == null ? null : block;
    }

    private static ItemContainer own(Ref<EntityStore> player, Store<EntityStore> store) {
        return InventoryComponent.getCombined(store, player, InventoryComponent.BACKPACK_STORAGE_HOTBAR);
    }

    void show(PlayerRef playerRef, Ref<EntityStore> player, Store<EntityStore> store, Consumer<String> send) {
        said = "";
        saidAt = 0;
        refresh(playerRef, player, store, send);
    }

    /** Says what's there again when something has changed. */
    void refresh(PlayerRef playerRef, Ref<EntityStore> player, Store<EntityStore> store, Consumer<String> send) {
        final long now = System.nanoTime();
        if (saidAt != 0 && now - saidAt < BETWEEN) return;
        saidAt = now;
        final ProcessingBenchBlock block = block();
        if (block == null) {
            if (!said.equals("none")) send.accept("WORK none");
            said = "none";
            return;
        }
        final String all = AnvilCraft.joined(lines(playerRef, block, player, store));
        if (all.equals(said)) return;
        said = all;
        send.accept(all);
    }

    private List<String> lines(PlayerRef playerRef, ProcessingBenchBlock block, Ref<EntityStore> player,
                               Store<EntityStore> store) {
        final List<String> lines = AnvilCraft.bench(world, site, player, store, playerRef);
        final int tier = site.tier(world);
        final CraftingRecipe doing = block.getRecipe();
        final float takes = doing != null ? block.getRecipeTimeSeconds(tier) : 0;
        final int done = takes > 0 ? (int) (100 * Math.max(0, Math.min(block.getInputProgress() / takes, 1))) : 0;
        final boolean fire = site.bench() instanceof ProcessingBench bench && bench.getFuel() != null && bench.getFuel().length > 0;
        lines.add("WORK load " + (!fire ? 0 : block.isActive() ? 2 : 1) + " " + (doing != null && (!fire || block.isActive()) ? done : -1));
        shown.clear();
        list(IN, block.getInputContainer(), playerRef, lines);
        list(FUEL, block.getFuelContainer(), playerRef, lines);
        list(OUT, block.getOutputContainer(), playerRef, lines);
        final ItemContainer own = own(player, store);
        final Map<String, Integer> first = new HashMap<>(), many = new HashMap<>();
        own.forEach((slot, stack) -> {
            if (ItemStack.isEmpty(stack)) return;
            many.merge(stack.getItemId(), stack.getQuantity(), Integer::sum);
            first.merge(stack.getItemId(), (int) slot, Math::min);
        });
        first.entrySet().stream().sorted(Map.Entry.comparingByValue()).forEach(entry -> {
            final ItemStack stack = own.getItemStack(entry.getValue().shortValue());
            if (ItemStack.isEmpty(stack)) return;
            if (CraftingPlugin.isValidCraftingMaterialForBench(site.bench(), stack)) {
                final int key = YOURS * EACH + entry.getValue();
                good(key, stack, many.get(entry.getKey()), playerRef, lines);
                makes(key, stack, tier, playerRef, lines);
            }
            if (burns(site, stack)) good(YOUR_FUEL * EACH + entry.getValue(), stack, many.get(entry.getKey()), playerRef, lines);
        });
        lines.add("WORK loaded");
        return lines;
    }

    private void list(int where, ItemContainer from, PlayerRef playerRef, List<String> lines) {
        from.forEach((slot, stack) -> {
            if (!ItemStack.isEmpty(stack)) good(where * EACH + slot, stack, stack.getQuantity(), playerRef, lines);
        });
    }

    private void good(int key, ItemStack stack, int count, PlayerRef playerRef, List<String> lines) {
        shown.put(key, stack.getItemId());
        lines.add("WORK good " + key + " " + count + " " + AnvilCraft.nameOf(stack.getItem(), playerRef) + "\t"
                + HeldItems.describeLoose(stack.getItem()));
    }

    /** What comes of it: how many go in at a time, the seconds that takes, and each thing it gives. */
    private void makes(int key, ItemStack stack, int tier, PlayerRef playerRef, List<String> lines) {
        CraftingRecipe best = null;
        int each = 0;
        for (CraftingRecipe recipe : CraftingPlugin.getBenchRecipes(site.bench())) {
            if (recipe.getInput() == null) continue;
            for (MaterialQuantity input : recipe.getInput()) {
                if (!CraftingManager.matches(input, stack)) continue;
                final boolean fits = !recipe.isRestrictedByBenchTierLevel(site.bench().getId(), tier);
                if (best == null || (fits && best.isRestrictedByBenchTierLevel(site.bench().getId(), tier))) {
                    best = recipe;
                    each = input.getQuantity();
                }
            }
        }
        if (best == null) return;
        if (best.isRestrictedByBenchTierLevel(site.bench().getId(), tier)) {
            lines.add("WORK short " + key);
            return;
        }
        int some = 0;
        for (ItemStack made : CraftingManager.getOutputItemStacks(best)) {
            if (ItemStack.isEmpty(made) || some++ >= 5) continue;
            lines.add("WORK makes " + key + " " + each + " " + made.getQuantity() + " " + Math.round(best.getTimeSeconds()) + " "
                    + AnvilCraft.nameOf(made.getItem(), playerRef) + "\t" + HeldItems.describeLoose(made.getItem()));
        }
    }

    /** Puts in the whole stack in the player's hand. */
    void lay(PlayerRef playerRef, Ref<EntityStore> player, Store<EntityStore> store, Consumer<String> send) {
        final ItemStack held = SwingHandler.heldItem(player, store);
        final ProcessingBenchBlock block = block();
        if (block != null && !ItemStack.isEmpty(held)) {
            final ItemContainer own = own(player, store);
            final int[] slot = {-1};
            own.forEach((at, stack) -> {
                if (stack == held || (slot[0] < 0 && held.equals(stack))) slot[0] = at;
            });
            final boolean fuel = !CraftingPlugin.isValidCraftingMaterialForBench(site.bench(), held);
            if (slot[0] >= 0) put(block, fuel, own, (short) slot[0], player, store);
        }
        show(playerRef, player, store, send);
    }

    /** PUT and TAKE move the stack with this key, all of it that fits; LIGHT needs no key. */
    void move(CraftMessage.Step step, int key, PlayerRef playerRef, Ref<EntityStore> player, Store<EntityStore> store,
              Consumer<String> send) {
        final ProcessingBenchBlock block = block();
        if (block != null && step == CraftMessage.Step.LIGHT) {
            final BenchBlock bench = BlockModule.getComponent(BenchBlock.getComponentType(), world, site.x(), site.y(), site.z());
            final BlockModule.BlockStateInfo state =
                    BlockModule.getComponent(BlockModule.BlockStateInfo.getComponentType(), world, site.x(), site.y(), site.z());
            if (bench != null) block.setActive(!block.isActive(), bench, state);
        } else if (block != null && key >= 0) {
            final int where = key / EACH;
            final short slot = (short) (key % EACH);
            final ItemContainer own = own(player, store);
            final ItemContainer from = switch (where) {
                case IN -> block.getInputContainer();
                case FUEL -> block.getFuelContainer();
                case OUT -> block.getOutputContainer();
                case YOURS, YOUR_FUEL -> own;
                default -> null;
            };
            final ItemStack stack = from != null && slot < from.getCapacity() ? from.getItemStack(slot) : null;
            // Things move while a hand carries them: only ever what you were shown there.
            if (!ItemStack.isEmpty(stack) && stack.getItemId().equals(shown.get(key))) {
                if (from == own && step == CraftMessage.Step.PUT) {
                    put(block, where == YOUR_FUEL, own, slot, player, store);
                } else if (from != own && step == CraftMessage.Step.TAKE) {
                    from.moveItemStackFromSlot(slot, InventoryComponent.getCombined(store, player, InventoryComponent.HOTBAR_FIRST));
                    SoundUtil.playItemSoundEvent(player, store, stack.getItem(), ItemSoundEvent.Drop);
                }
            }
        }
        show(playerRef, player, store, send);
    }

    private static void put(ProcessingBenchBlock block, boolean fuel, ItemContainer own, short slot,
                            Ref<EntityStore> player, Store<EntityStore> store) {
        final ItemStack stack = own.getItemStack(slot);
        own.moveItemStackFromSlot(slot, fuel ? block.getFuelContainer() : block.getInputContainer());
        SoundUtil.playItemSoundEvent(player, store, stack.getItem(), ItemSoundEvent.Drop);
    }
}
