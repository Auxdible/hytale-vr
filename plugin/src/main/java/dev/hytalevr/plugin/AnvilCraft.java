package dev.hytalevr.plugin;

import com.hypixel.hytale.builtin.adventure.memories.MemoriesPlugin;
import com.hypixel.hytale.builtin.crafting.CraftingPlugin;
import com.hypixel.hytale.builtin.crafting.component.BenchBlock;
import com.hypixel.hytale.builtin.crafting.component.CraftingManager;
import com.hypixel.hytale.component.Ref;
import com.hypixel.hytale.component.Store;
import com.hypixel.hytale.math.vector.Transform;
import com.hypixel.hytale.protocol.BenchRequirement;
import com.hypixel.hytale.protocol.GameMode;
import com.hypixel.hytale.protocol.ItemResourceType;
import com.hypixel.hytale.protocol.SoundCategory;
import com.hypixel.hytale.server.core.asset.type.blocktype.config.BlockType;
import com.hypixel.hytale.server.core.asset.type.blocktype.config.RotationTuple;
import com.hypixel.hytale.server.core.asset.type.blocktype.config.bench.BenchTierLevel;
import com.hypixel.hytale.server.core.asset.type.item.config.CraftingRecipe;
import com.hypixel.hytale.server.core.asset.type.item.config.Item;
import com.hypixel.hytale.server.core.asset.type.particle.config.ParticleSystem;
import com.hypixel.hytale.server.core.asset.type.soundevent.config.SoundEvent;
import com.hypixel.hytale.server.core.entity.entities.Player;
import com.hypixel.hytale.server.core.entity.entities.player.windows.MaterialExtraResourcesSection;
import com.hypixel.hytale.server.core.inventory.InventoryComponent;
import com.hypixel.hytale.server.core.inventory.ItemStack;
import com.hypixel.hytale.server.core.inventory.MaterialQuantity;
import com.hypixel.hytale.server.core.inventory.container.CombinedItemContainer;
import com.hypixel.hytale.server.core.inventory.container.ItemContainer;
import com.hypixel.hytale.server.core.modules.block.BlockModule;
import com.hypixel.hytale.server.core.universe.PlayerRef;
import com.hypixel.hytale.server.core.universe.world.ParticleUtil;
import com.hypixel.hytale.server.core.universe.world.SoundUtil;
import com.hypixel.hytale.server.core.universe.world.World;
import com.hypixel.hytale.server.core.universe.world.storage.EntityStore;
import com.hypixel.hytale.server.core.util.TargetUtil;
import java.util.ArrayList;
import java.util.Comparator;
import java.util.List;
import java.util.Map;
import java.util.TreeMap;
import java.util.Locale;
import java.util.UUID;
import java.util.function.Consumer;
import org.joml.Vector3d;

/**
 * Making weapons by hand at the Blacksmith's Anvil: a metal bar laid on it, a
 * weapon chosen, and a blow of the hammer for every second Hytale would take.
 * Hytale's own crafting makes the weapon on the last blow, with its rules for
 * materials, recipes and bench levels; nothing is used up before that.
 */
final class AnvilCraft {
    private static final String BENCH = "Weapon_Bench";
    private static final String METAL = "Metal_Bars";
    private static final String HAMMER = "Tool_Hammer_Iron";
    private static final String CLANG = "SFX_Metal_Hit";
    private static final String SPARKS = "Block_Hit_Metal";
    /** How far the anvil may be from the eye, in blocks. */
    private static final double REACH = 3;
    /** Blows closer together than this are one, in nanoseconds. */
    private static final long BETWEEN = 150_000_000L;

    /** The anvil a player is at. */
    private record Site(BlockType type, int turn, int x, int y, int z, double[] bar) {
        boolean same(Site other) {
            return x == other.x && y == other.y && z == other.z;
        }
    }

    private record Choice(CraftingRecipe recipe, int blows, boolean can) {}

    /** What's being made, from the bar being laid down until it's done or given up. */
    private static final class Work {
        UUID player;
        World world;
        Site site;
        String bar;
        List<Choice> choices;
        /** The bars to choose from, until one of them is down. */
        List<String> metals;
        int picked = -1, struck;
        long struckAt;
    }

    private Work work;

    /** Whether a player has metal for the anvil they're at, looked up once a second. */
    private record Stock(UUID player, Site site, long at, boolean any) {}

    private Stock stock;

    /** Must run on the player's world thread. Answers through {@code send}, a line at a time. */
    void handle(PlayerRef playerRef, World world, CraftMessage message, Consumer<String> send) {
        final Ref<EntityStore> player = playerRef.getReference();
        if (player == null || !player.isValid()) return;
        final Store<EntityStore> store = world.getEntityStore().getStore();
        final Transform look = TargetUtil.getLook(player, store);
        if (look == null) return;
        final Vector3d at = look.getPosition(), way = look.getDirection();
        final double[] eye = {at.x, at.y, at.z};
        final Site site = nearest(world, eye);
        if (work != null && (site == null || work.world != world || !work.player.equals(playerRef.getUuid())
                || !work.site.same(site))) {
            work = null;
            send.accept("WORK none");
        }
        switch (message.step()) {
            case LOOK -> {
                final double[] serverLook = RayMath.normalize(way.x, way.y, way.z);
                final AxisMapping axes = serverLook != null ? HeadCheck.AXES.note(message.look(), serverLook) : null;
                if (axes != null) send.accept("ANVIL " + message.id() + where(site, eye, axes,
                        stocked(playerRef, world, site, player, store), player, store));
            }
            case OPEN -> open(playerRef, world, site, player, store, send);
            case LAY -> {
                final String bar = barIn(player, store, site);
                if (bar == null) {
                    work = null;
                    send.accept("WORK none");
                } else {
                    lay(playerRef, world, site, bar, player, store, send);
                }
            }
            case PICK -> {
                if (work == null || work.metals == null) pick(message.choice(), send);
                else if (message.choice() >= 0 && message.choice() < work.metals.size())
                    lay(playerRef, world, site, work.metals.get(message.choice()), player, store, send);
            }
            case BLOW -> blow(playerRef, world, player, store, send);
            case STOP -> work = null;
        }
    }

    /** " flags" (1 an anvil, 2 the held item is metal for it, 4 there's metal at hand), the bar's place from the eye, and the anvil's front and length. */
    private static String where(Site site, double[] eye, AxisMapping axes, boolean stocked,
                                Ref<EntityStore> player, Store<EntityStore> store) {
        if (site == null) return " 0 0 0 0 0 0 0 0 0 0";
        final int quarters = quarters(site.turn);
        final double[] from = axes.apply(new double[] {site.bar[0] - eye[0], site.bar[1] - eye[1], site.bar[2] - eye[2]});
        final double[] front = axes.apply(AnvilMath.turn(AnvilMath.FRONT, quarters));
        final double[] along = axes.apply(AnvilMath.turn(AnvilMath.ALONG, quarters));
        return String.format(Locale.ROOT, " %d %.4f %.4f %.4f %.3f %.3f %.3f %.3f %.3f %.3f",
                1 + (barIn(player, store, site) != null ? 2 : 0) + (stocked ? 4 : 0), from[0], from[1], from[2], front[0], front[1], front[2],
                along[0], along[1], along[2]);
    }

    private static int quarters(int turn) {
        return RotationTuple.get(turn).yaw().ordinal();
    }

    private static Site nearest(World world, double[] eye) {
        final Site[] best = new Site[1];
        final double[] apart = {REACH};
        HeadCheck.blocks(world.getChunkStore(), eye, eye, REACH, (type, turn, x, y, z) -> {
            if (type.getBench() == null || !BENCH.equals(type.getBench().getId())) return;
            final double[] bar = AnvilMath.bar(x, y, z, quarters(turn));
            final double away = Math.sqrt(Math.pow(bar[0] - eye[0], 2) + Math.pow(bar[1] - eye[1], 2)
                    + Math.pow(bar[2] - eye[2], 2));
            if (away >= apart[0]) return;
            apart[0] = away;
            best[0] = new Site(type, turn, x, y, z, bar);
        });
        return best[0];
    }

    /** The id of the metal bar in the player's hand, if this anvil makes anything of it. */
    private static String barIn(Ref<EntityStore> player, Store<EntityStore> store, Site site) {
        final ItemStack held = SwingHandler.heldItem(player, store);
        if (site == null || ItemStack.isEmpty(held)) return null;
        final Item item = held.getItem();
        if (!isOf(item, METAL)) return null;
        for (CraftingRecipe recipe : CraftingPlugin.getBenchRecipes(site.type.getBench())) {
            if (takes(recipe, item.getId())) return item.getId();
        }
        return null;
    }

    private boolean stocked(PlayerRef playerRef, World world, Site site, Ref<EntityStore> player,
                            Store<EntityStore> store) {
        if (site == null) return false;
        final long now = System.nanoTime();
        if (stock == null || !stock.player.equals(playerRef.getUuid()) || !stock.site.same(site)
                || now - stock.at > 1_000_000_000L)
            stock = new Stock(playerRef.getUuid(), site, now, !metals(world, site, player, store).isEmpty());
        return stock.any;
    }

    /** The bars this anvil makes things of that the player has, on them or in the chests around it; in Creative, all. */
    private static List<String> metals(World world, Site site, Ref<EntityStore> player, Store<EntityStore> store) {
        final Player self = store.getComponent(player, Player.getComponentType());
        if (self == null) return List.of();
        final Map<String, MaterialQuantity> bars = new TreeMap<>();
        for (CraftingRecipe recipe : CraftingPlugin.getBenchRecipes(site.type.getBench())) {
            if (recipe.getInput() == null || itemOf(recipe.getPrimaryOutput()) == null) continue;
            for (MaterialQuantity input : recipe.getInput())
                if (input.getItemId() != null && isOf(itemOf(input), METAL)) bars.putIfAbsent(input.getItemId(), input);
        }
        if (self.getGameMode() != GameMode.Creative) {
            final ItemContainer from = materials(world, site, tier(world, site), player, store);
            bars.values().removeIf(bar -> from.countRemovableMaterial(bar) <= 0);
        }
        return new ArrayList<>(bars.keySet());
    }

    /** Begins without a bar being touched to it: the held one goes down, or the only one there is, or they're shown. */
    private void open(PlayerRef playerRef, World world, Site site, Ref<EntityStore> player, Store<EntityStore> store,
                      Consumer<String> send) {
        final String held = barIn(player, store, site);
        final List<String> metals = site == null ? List.of()
                : held != null ? List.of(held) : metals(world, site, player, store);
        if (metals.isEmpty()) {
            work = null;
            send.accept("WORK none");
            return;
        }
        if (metals.size() == 1) {
            lay(playerRef, world, site, metals.get(0), player, store, send);
            return;
        }
        final Work begun = new Work();
        begun.player = playerRef.getUuid();
        begun.world = world;
        begun.site = site;
        begun.metals = metals;
        work = begun;
        send.accept("WORK metals " + metals.size());
        for (int i = 0; i < metals.size(); i++)
            send.accept("WORK item " + i + " 1 1 0 0 0 "
                    + HeldItems.describeLoose(Item.getAssetMap().getAsset(metals.get(i))));
    }

    private static boolean isOf(Item item, String resource) {
        if (item == null || item.getResourceTypes() == null) return false;
        for (ItemResourceType type : item.getResourceTypes()) if (resource.equals(type.id)) return true;
        return false;
    }

    private static boolean takes(CraftingRecipe recipe, String id) {
        if (recipe.getInput() == null || itemOf(recipe.getPrimaryOutput()) == null) return false;
        for (MaterialQuantity input : recipe.getInput()) if (id.equals(input.getItemId())) return true;
        return false;
    }

    private static Item itemOf(MaterialQuantity material) {
        return material != null && material.getItemId() != null
                ? Item.getAssetMap().getAsset(material.getItemId()) : null;
    }

    private static int tier(World world, Site site) {
        final BenchBlock bench = BlockModule.getComponent(BenchBlock.getComponentType(), world, site.x, site.y, site.z);
        return bench != null ? bench.getTierLevel() : 1;
    }

    /** What the bench may take: the player's own things, then the chests around it. */
    private static ItemContainer materials(World world, Site site, int tier, Ref<EntityStore> player,
                                           Store<EntityStore> store) {
        final MaterialExtraResourcesSection chests = new MaterialExtraResourcesSection();
        CraftingManager.feedExtraResourcesSection(world, world.getChunkStore(), site.x, site.y, site.z, site.type,
                site.turn, site.type.getBench(), tier, chests);
        return new CombinedItemContainer(
                InventoryComponent.getCombined(store, player, InventoryComponent.BACKPACK_STORAGE_HOTBAR),
                chests.getItemContainer());
    }

    /** Puts the bar down and says what can be made of it. */
    private void lay(PlayerRef playerRef, World world, Site site, String bar, Ref<EntityStore> player,
                     Store<EntityStore> store, Consumer<String> send) {
        final Player self = store.getComponent(player, Player.getComponentType());
        if (self == null) return;
        final List<CraftingRecipe> recipes = new ArrayList<>();
        for (CraftingRecipe recipe : CraftingPlugin.getBenchRecipes(site.type.getBench()))
            if (takes(recipe, bar)) recipes.add(recipe);
        // The same order for every metal.
        recipes.sort(Comparator.comparing(recipe -> recipe.getPrimaryOutput().getItemId()));
        final int tier = tier(world, site);
        final BenchTierLevel level = site.type.getBench().getTierLevel(tier);
        final float saved = level != null ? level.getCraftingTimeReductionModifier() : 0;
        final ItemContainer from = materials(world, site, tier, player, store);
        final boolean creative = self.getGameMode() == GameMode.Creative;
        final Work begun = new Work();
        begun.player = playerRef.getUuid();
        begun.world = world;
        begun.site = site;
        begun.bar = bar;
        begun.choices = new ArrayList<>();
        final List<String> lines = new ArrayList<>();
        for (CraftingRecipe recipe : recipes) {
            final int number = begun.choices.size();
            // -1 a recipe you don't have yet, else the level the bench needs, 0 when it's good enough.
            final int lock = lock(recipe, tier, self, world);
            MaterialQuantity lacking = null;
            int have = 0;
            for (MaterialQuantity input : recipe.getInput()) {
                if (creative) break;
                have = from.countRemovableMaterial(input);
                if (have >= input.getQuantity()) continue;
                lacking = input;
                break;
            }
            final int blows = AnvilMath.blows(recipe.getTimeSeconds(), saved);
            final boolean can = lock == 0 && lacking == null;
            begun.choices.add(new Choice(recipe, blows, can));
            lines.add("WORK item " + number + " " + blows + " " + (can ? 1 : 0) + " " + lock + " "
                    + (lacking != null ? have : 0) + " " + (lacking != null ? lacking.getQuantity() : 0) + " "
                    + HeldItems.describeLoose(itemOf(recipe.getPrimaryOutput())));
            final Item shown = lock == 0 && lacking != null ? example(lacking, from) : null;
            if (shown != null) lines.add("WORK missing " + number + " " + HeldItems.describeLoose(shown));
        }
        if (begun.choices.isEmpty()) return;
        work = begun;
        send.accept("WORK lay " + begun.choices.size() + " "
                + HeldItems.describeLoose(Item.getAssetMap().getAsset(bar)));
        final Item hammer = Item.getAssetMap().getAsset(HAMMER);
        if (hammer != null) send.accept("WORK hammer " + HeldItems.describeLoose(hammer));
        lines.forEach(send);
    }

    private static int lock(CraftingRecipe recipe, int tier, Player player, World world) {
        final String made = recipe.getPrimaryOutput().getItemId();
        if (recipe.isKnowledgeRequired() && !player.getPlayerConfigData().getKnownRecipes().contains(made)) return -1;
        if (recipe.getRequiredMemoriesLevel() > 1
                && MemoriesPlugin.get().getMemoriesLevel(world.getGameplayConfig()) < recipe.getRequiredMemoriesLevel())
            return -1;
        if (!recipe.isRestrictedByBenchTierLevel(BENCH, tier)) return 0;
        int needed = 0;
        for (BenchRequirement bench : recipe.getBenchRequirement())
            if (BENCH.equals(bench.id)) needed = Math.max(needed, bench.requiredTierLevel);
        return needed;
    }

    /** An item to stand for a material: itself, or for "any wood" one of its kind. */
    private static Item example(MaterialQuantity material, ItemContainer from) {
        if (material.getItemId() != null) return itemOf(material);
        final String kind = material.getResourceTypeId();
        if (kind == null) return null;
        final Item[] found = new Item[1];
        from.forEach((slot, stack) -> {
            if (found[0] == null && isOf(stack.getItem(), kind)) found[0] = stack.getItem();
        });
        if (found[0] != null) return found[0];
        return Item.getAssetMap().getAssetMap().values().stream().filter(item -> isOf(item, kind))
                .min(Comparator.comparing((Item item) -> item.getId().length()).thenComparing(Item::getId)).orElse(null);
    }

    private void pick(int choice, Consumer<String> send) {
        if (work == null) {
            send.accept("WORK none");
            return;
        }
        final boolean can = choice >= 0 && choice < work.choices.size() && work.choices.get(choice).can;
        work.picked = can ? choice : -1;
        work.struck = 0;
        send.accept("WORK picked " + work.picked);
    }

    private void blow(PlayerRef playerRef, World world, Ref<EntityStore> player, Store<EntityStore> store,
                      Consumer<String> send) {
        if (work == null || work.picked < 0) {
            send.accept(work == null ? "WORK none" : "WORK picked -1");
            return;
        }
        final long now = System.nanoTime();
        if (work.struck > 0 && now - work.struckAt < BETWEEN) return;
        work.struckAt = now;
        final Choice choice = work.choices.get(work.picked);
        final Site site = work.site;
        final double[] bar = site.bar;
        sound(SoundEvent.getAssetMap().getIndexOrDefault(CLANG, 0), bar, store);
        if (ParticleSystem.getAssetMap().getAsset(SPARKS) != null)
            ParticleUtil.spawnParticleEffect(SPARKS, new Vector3d(bar[0], bar[1] + 0.1, bar[2]), store);
        if (++work.struck < choice.blows) {
            send.accept("WORK blow " + work.struck + " " + choice.blows);
            return;
        }
        final int picked = work.picked;
        final String metal = work.bar;
        work = null;
        if (craft(world, site, choice.recipe, player, store)) {
            sound(site.type.getBench().getCompletedSoundEventIndex(), bar, store);
            send.accept("WORK done " + picked);
        } else {
            // Something changed meanwhile, such as the materials: choose again from what there is now.
            send.accept("WORK failed " + picked);
            lay(playerRef, world, site, metal, player, store, send);
        }
    }

    private static void sound(int index, double[] at, Store<EntityStore> store) {
        if (index > 0) SoundUtil.playSoundEvent3d(index, SoundCategory.SFX, at[0], at[1], at[2], store);
    }

    /** Hytale's own crafting, as if its bench screen had been opened for just this. */
    private static boolean craft(World world, Site site, CraftingRecipe recipe, Ref<EntityStore> player,
                                 Store<EntityStore> store) {
        final CraftingManager crafting = store.getComponent(player, CraftingManager.getComponentType());
        if (crafting == null || crafting.hasBenchSet()) return false;
        final ItemContainer from = materials(world, site, tier(world, site), player, store);
        crafting.setBench(world.getChunkStore(), site.x, site.y, site.z, site.type);
        try {
            return crafting.craftItem(player, store, recipe, 1, from);
        } finally {
            crafting.clearBench(player, store);
        }
    }
}
