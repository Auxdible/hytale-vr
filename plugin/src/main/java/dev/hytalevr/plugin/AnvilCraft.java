package dev.hytalevr.plugin;

import com.hypixel.hytale.builtin.adventure.memories.MemoriesPlugin;
import com.hypixel.hytale.builtin.crafting.CraftingPlugin;
import com.hypixel.hytale.builtin.crafting.component.BenchBlock;
import com.hypixel.hytale.builtin.crafting.component.CraftingManager;
import com.hypixel.hytale.builtin.crafting.window.SimpleCraftingWindow;
import com.hypixel.hytale.component.Ref;
import com.hypixel.hytale.component.Store;
import com.hypixel.hytale.math.vector.Transform;
import com.hypixel.hytale.protocol.BenchRequirement;
import com.hypixel.hytale.protocol.GameMode;
import com.hypixel.hytale.protocol.ItemResourceType;
import com.hypixel.hytale.protocol.SoundCategory;
import com.hypixel.hytale.server.core.asset.type.blocktype.config.BlockType;
import com.hypixel.hytale.server.core.asset.type.blocktype.config.RotationTuple;
import com.hypixel.hytale.server.core.asset.type.blocktype.config.bench.Bench;
import com.hypixel.hytale.server.core.asset.type.blocktype.config.bench.BenchTierLevel;
import com.hypixel.hytale.server.core.asset.type.blocktype.config.bench.BenchUpgradeRequirement;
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
import com.hypixel.hytale.server.core.modules.i18n.I18nModule;
import com.hypixel.hytale.server.core.universe.PlayerRef;
import com.hypixel.hytale.server.core.universe.world.ParticleUtil;
import com.hypixel.hytale.server.core.universe.world.SoundUtil;
import com.hypixel.hytale.server.core.universe.world.World;
import com.hypixel.hytale.server.core.universe.world.storage.EntityStore;
import com.hypixel.hytale.server.core.util.TargetUtil;
import java.util.ArrayList;
import java.util.Comparator;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.Locale;
import java.util.UUID;
import java.util.concurrent.ConcurrentHashMap;
import java.util.function.Consumer;
import org.joml.Vector3d;

/**
 * Making weapons by hand at the Blacksmith's Anvil: a metal chosen or a bar
 * laid on it, a weapon chosen, and a blow of the hammer for every second Hytale
 * would take. Hytale's own crafting makes the weapon on the last blow, with its
 * rules for materials, recipes and bench levels; nothing is used up before that.
 * The anvil itself is made better the same way. For a player who crafts by hand
 * Hytale's own menu for it stays shut (see {@link AnvilMenu}).
 */
final class AnvilCraft {
    private static final String BENCH = "Weapon_Bench";
    private static final String METAL = "Metal_Bars";
    private static final String HAMMER = "Tool_Hammer_Iron";
    private static final String CLANG = "SFX_Metal_Hit";
    private static final String SPARKS = "Block_Hit_Metal";
    /** How far the anvil may be from the eye, in blocks. */
    private static final double REACH = 6;
    /** Blows closer together than this are one, in nanoseconds. */
    private static final long BETWEEN = 150_000_000L;

    /** The anvil a player is at. */
    private record Site(BlockType type, int turn, int x, int y, int z, double[] bar) {
        boolean same(Site other) {
            return x == other.x && y == other.y && z == other.z;
        }
    }

    private record Choice(CraftingRecipe recipe, int blows, boolean can) {}

    /** What the weapons are sorted by: the bar they take, or null for those made without metal. */
    private record Metal(String bar, Item shown, int have) {}

    /** What's being made, from the bar being laid down until it's done or given up. */
    private static final class Work {
        UUID player;
        World world;
        Site site;
        String bar;
        /** The weapons to choose from, once a metal is chosen. */
        List<Choice> choices;
        /** The metals to choose from, until then. */
        List<Metal> metals;
        int picked = -1, struck;
        /** The anvil itself is being made better, in this many blows; 0 when it isn't. */
        int upgrade;
        long struckAt;
    }

    /** How long a player still counts as crafting by hand after their mod last asked. */
    private static final long BY_HAND = 3_000_000_000L;
    private static final Map<UUID, Long> LAST_ASKED = new ConcurrentHashMap<>();

    private Work work;

    /** Whether this bench keeps its menu shut for this player, since they craft at it by hand. */
    static boolean byHand(UUID player, BlockType type) {
        final Long asked = LAST_ASKED.get(player);
        return asked != null && System.nanoTime() - asked < BY_HAND && type != null && type.getBench() != null
                && BENCH.equals(type.getBench().getId());
    }

    /** Must run on the player's world thread. Answers through {@code send}, a line at a time. */
    void handle(PlayerRef playerRef, World world, CraftMessage message, Consumer<String> send) {
        final Ref<EntityStore> player = playerRef.getReference();
        if (player == null || !player.isValid()) return;
        final Store<EntityStore> store = world.getEntityStore().getStore();
        final Transform look = TargetUtil.getLook(player, store);
        if (look == null) return;
        final Vector3d at = look.getPosition(), way = look.getDirection();
        final double[] eye = {at.x, at.y, at.z};
        final Site site = nearest(world, eye, work != null ? work.site : null);
        if (message.step() == CraftMessage.Step.STOP) LAST_ASKED.remove(playerRef.getUuid());
        else LAST_ASKED.put(playerRef.getUuid(), System.nanoTime());
        if (work != null && (site == null || work.world != world || !work.player.equals(playerRef.getUuid())
                || !work.site.same(site))) {
            work = null;
            send.accept("WORK none");
        }
        switch (message.step()) {
            case LOOK -> {
                final double[] serverLook = RayMath.normalize(way.x, way.y, way.z);
                final AxisMapping axes = serverLook != null ? HeadCheck.AXES.note(message.look(), serverLook) : null;
                if (axes != null) send.accept("ANVIL " + message.id() + where(site, eye, axes, player, store));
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
                    lay(playerRef, world, site, work.metals.get(message.choice()).bar, player, store, send);
            }
            case BACK -> back(playerRef, world, site, player, store, send);
            case UPGRADE -> upgrade(world, player, store, send);
            case BLOW -> blow(playerRef, world, player, store, send);
            case STOP -> work = null;
        }
    }

    /** " flags" (1 an anvil, 2 the held item is metal for it), the bar's place from the eye, and the anvil's front and length. */
    private static String where(Site site, double[] eye, AxisMapping axes, Ref<EntityStore> player,
                                Store<EntityStore> store) {
        if (site == null) return " 0 0 0 0 0 0 0 0 0 0";
        final int quarters = quarters(site.turn);
        final double[] from = axes.apply(new double[] {site.bar[0] - eye[0], site.bar[1] - eye[1], site.bar[2] - eye[2]});
        final double[] front = axes.apply(AnvilMath.turn(AnvilMath.FRONT, quarters));
        final double[] along = axes.apply(AnvilMath.turn(AnvilMath.ALONG, quarters));
        return String.format(Locale.ROOT, " %d %.4f %.4f %.4f %.3f %.3f %.3f %.3f %.3f %.3f",
                barIn(player, store, site) != null ? 3 : 1, from[0], from[1], from[2], front[0], front[1], front[2],
                along[0], along[1], along[2]);
    }

    private static int quarters(int turn) {
        return RotationTuple.get(turn).yaw().ordinal();
    }

    /** The anvil closest to the eye, but the one being worked at for as long as it's within reach. */
    private static Site nearest(World world, double[] eye, Site kept) {
        final Site[] best = new Site[1];
        final double[] apart = {REACH};
        HeadCheck.blocks(world.getChunkStore(), eye, eye, REACH, (type, turn, x, y, z) -> {
            if (type.getBench() == null || !BENCH.equals(type.getBench().getId())) return;
            final double[] bar = AnvilMath.bar(x, y, z, quarters(turn));
            final double away = Math.sqrt(Math.pow(bar[0] - eye[0], 2) + Math.pow(bar[1] - eye[1], 2)
                    + Math.pow(bar[2] - eye[2], 2));
            if (away >= apart[0]) return;
            best[0] = new Site(type, turn, x, y, z, bar);
            apart[0] = kept != null && kept.same(best[0]) ? 0 : away;
        });
        return best[0];
    }

    /** The id of the metal bar in the player's hand, if this anvil makes anything of it. */
    private static String barIn(Ref<EntityStore> player, Store<EntityStore> store, Site site) {
        final ItemStack held = SwingHandler.heldItem(player, store);
        if (site == null || ItemStack.isEmpty(held)) return null;
        final Item item = held.getItem();
        if (!isMetal(item)) return null;
        for (CraftingRecipe recipe : CraftingPlugin.getBenchRecipes(site.type.getBench())) {
            if (takes(recipe, item.getId())) return item.getId();
        }
        return null;
    }

    /** A metal bar; bronze ones lack the kind the others have. */
    private static boolean isMetal(Item item) {
        return item != null && (isOf(item, METAL) || item.getId().contains("Ingredient_Bar_"));
    }

    /** The bar a recipe takes, or null. */
    private static String metalOf(CraftingRecipe recipe) {
        for (MaterialQuantity input : recipe.getInput()) if (isMetal(itemOf(input))) return input.getItemId();
        return null;
    }

    private static List<CraftingRecipe> recipes(Site site) {
        final List<CraftingRecipe> recipes = new ArrayList<>();
        for (CraftingRecipe recipe : CraftingPlugin.getBenchRecipes(site.type.getBench()))
            if (recipe.getInput() != null && itemOf(recipe.getPrimaryOutput()) != null) recipes.add(recipe);
        // The same order for every metal.
        recipes.sort(Comparator.comparing(recipe -> recipe.getPrimaryOutput().getItemId()));
        return recipes;
    }

    /** Begins with the held bar, or shows every metal there is, those you have none of too. */
    private void open(PlayerRef playerRef, World world, Site site, Ref<EntityStore> player, Store<EntityStore> store,
                      Consumer<String> send) {
        final String held = barIn(player, store, site);
        if (held != null) lay(playerRef, world, site, held, player, store, send);
        else metals(playerRef, world, site, player, store, send);
    }

    private void metals(PlayerRef playerRef, World world, Site site, Ref<EntityStore> player,
                        Store<EntityStore> store, Consumer<String> send) {
        work = null;
        final Player self = store.getComponent(player, Player.getComponentType());
        if (site == null || self == null) {
            send.accept("WORK none");
            return;
        }
        final Stock stock = stock(world, site, player, store);
        final Map<String, Metal> metals = new HashMap<>();
        Item plain = null;
        for (CraftingRecipe recipe : recipes(site)) {
            final String bar = metalOf(recipe);
            if (bar == null) {
                if (plain == null) plain = itemOf(recipe.getPrimaryOutput());
                continue;
            }
            for (MaterialQuantity input : recipe.getInput())
                if (bar.equals(input.getItemId()))
                    metals.computeIfAbsent(bar, id -> new Metal(id, itemOf(input), stock.from.countRemovableMaterial(input)));
        }
        final Work begun = begin(playerRef, world, site);
        begun.metals = new ArrayList<>(metals.values());
        begun.metals.sort(Comparator.comparingInt((Metal metal) -> metal.shown.getItemLevel()).thenComparing(Metal::bar));
        if (plain != null) begun.metals.add(new Metal(null, plain, 1));
        work = begun;
        final boolean creative = self.getGameMode() == GameMode.Creative;
        final List<String> lines = bench(world, site, stock, creative, playerRef);
        lines.add("WORK metals " + begun.metals.size());
        for (int i = 0; i < begun.metals.size(); i++) {
            final Metal metal = begun.metals.get(i);
            lines.add("WORK item " + i + " 1 " + (creative || metal.have > 0 ? 1 : 0) + " 0 "
                    + HeldItems.describeLoose(metal.shown));
            lines.add("WORK name " + i + " " + (metal.bar == null ? "Without metal"
                    : nameOf(metal.shown, playerRef) + (creative ? "" : " (" + metal.have + ")")));
        }
        send.accept(String.join("\n", lines));
    }

    private static Work begin(PlayerRef playerRef, World world, Site site) {
        final Work begun = new Work();
        begun.player = playerRef.getUuid();
        begun.world = world;
        begun.site = site;
        return begun;
    }

    /** From hammering to the weapons, from those to the metals, and from those to nothing. */
    private void back(PlayerRef playerRef, World world, Site site, Ref<EntityStore> player, Store<EntityStore> store,
                      Consumer<String> send) {
        if (work != null && work.picked >= 0 && work.struck == 0) {
            pick(-1, send);
        } else if (work != null && (work.choices != null || work.upgrade > 0)) {
            metals(playerRef, world, site, player, store, send);
        } else {
            work = null;
            send.accept("WORK none");
        }
    }

    /** What the bench may take, and how many chests around it count. */
    private record Stock(ItemContainer from, int chests) {}

    private static Stock stock(World world, Site site, Ref<EntityStore> player, Store<EntityStore> store) {
        final MaterialExtraResourcesSection near = new MaterialExtraResourcesSection();
        final int chests = CraftingManager.feedExtraResourcesSection(world, world.getChunkStore(), site.x, site.y,
                site.z, site.type, site.turn, site.type.getBench(), tier(world, site), near);
        return new Stock(new CombinedItemContainer(
                InventoryComponent.getCombined(store, player, InventoryComponent.BACKPACK_STORAGE_HOTBAR),
                near.getItemContainer()), chests);
    }

    /** The anvil's name, level and chests, and what the next level takes. */
    private static List<String> bench(World world, Site site, Stock stock, boolean creative, PlayerRef playerRef) {
        final int tier = tier(world, site);
        final Bench bench = site.type.getBench();
        int most = Math.max(tier, 1);
        while (most < 20 && takes(bench.getUpgradeRequirement(most))) most++;
        final List<String> parts = new ArrayList<>();
        boolean can = tier < most;
        if (can)
            for (MaterialQuantity input : bench.getUpgradeRequirement(tier).getInput())
                can &= part(-1, input, stock.from, creative, playerRef, parts);
        final Item block = site.type.getItem();
        final List<String> lines = new ArrayList<>();
        lines.add("WORK bench " + tier + " " + most + " " + stock.chests + " " + (can ? 1 : 0) + " "
                + (block != null ? nameOf(block, playerRef) : "Blacksmith's Anvil"));
        lines.addAll(parts);
        final Item hammer = Item.getAssetMap().getAsset(HAMMER);
        if (hammer != null) lines.add("WORK hammer " + HeldItems.describeLoose(hammer));
        return lines;
    }

    private static boolean takes(BenchUpgradeRequirement next) {
        return next != null && next.getInput() != null && next.getInput().length > 0;
    }

    /** Adds a line for a material, with how many there are and are needed. Whether there's enough. */
    private static boolean part(int number, MaterialQuantity input, ItemContainer from, boolean creative,
                                PlayerRef playerRef, List<String> lines) {
        final int need = input.getQuantity(), there = from.countRemovableMaterial(input);
        final int have = creative ? Math.max(there, need) : there;
        final Item shown = example(input, from);
        String name = shown != null ? nameOf(shown, playerRef) : "?";
        if (input.getItemId() == null && input.getResourceTypeId() != null)
            name = words("server.resourceType." + input.getResourceTypeId() + ".name",
                    input.getResourceTypeId().replace('_', ' '), playerRef);
        lines.add("WORK part " + number + " " + have + " " + need + " " + name + "\t"
                + (shown != null ? HeldItems.describeLoose(shown) : ""));
        return have >= need;
    }

    private static String nameOf(Item item, PlayerRef playerRef) {
        return OffHand.name(new ItemStack(item.getId()), playerRef).replaceAll("\\p{Cntrl}", " ");
    }

    private static String words(String key, String otherwise, PlayerRef playerRef) {
        final I18nModule module = I18nModule.get();
        final String said = module == null ? null : module.getMessage(playerRef.getLanguage(), key);
        return said == null || said.isBlank() || said.equals(key) ? otherwise : said.replaceAll("\\p{Cntrl}", " ");
    }

    /** Puts the anvil itself under the hammer, when there's enough to make it better. */
    private void upgrade(World world, Ref<EntityStore> player, Store<EntityStore> store, Consumer<String> send) {
        final Player self = store.getComponent(player, Player.getComponentType());
        if (work == null || self == null || !canUpgrade(world, work.site, self, player, store)) {
            send.accept("WORK none");
            work = null;
            return;
        }
        final BenchUpgradeRequirement next = work.site.type.getBench().getUpgradeRequirement(tier(world, work.site));
        work.metals = null;
        work.choices = null;
        work.picked = -1;
        work.struck = 0;
        work.upgrade = Math.max(AnvilMath.blows(next.getTimeSeconds(), 0), 3);
        send.accept("WORK upgrade " + work.upgrade);
    }

    private static boolean canUpgrade(World world, Site site, Player self, Ref<EntityStore> player,
                                      Store<EntityStore> store) {
        final BenchUpgradeRequirement next = site.type.getBench().getUpgradeRequirement(tier(world, site));
        if (!takes(next)) return false;
        if (self.getGameMode() == GameMode.Creative) return true;
        final ItemContainer from = stock(world, site, player, store).from;
        for (MaterialQuantity input : next.getInput())
            if (from.countRemovableMaterial(input) < input.getQuantity()) return false;
        return true;
    }

    /** Hytale's own upgrade, as if it had been asked for on the bench's screen and its time had passed. */
    private static boolean makeBetter(World world, Site site, Ref<EntityStore> player, Store<EntityStore> store) {
        final CraftingManager crafting = store.getComponent(player, CraftingManager.getComponentType());
        final BenchBlock block = BlockModule.getComponent(BenchBlock.getComponentType(), world, site.x, site.y, site.z);
        if (crafting == null || block == null || crafting.hasBenchSet()) return false;
        final int before = block.getTierLevel();
        final BenchUpgradeRequirement next = site.type.getBench().getUpgradeRequirement(before);
        if (!takes(next)) return false;
        final SimpleCraftingWindow window = new SimpleCraftingWindow(world.getChunkStore(), site.x, site.y, site.z,
                site.turn, site.type, block);
        CraftingManager.feedExtraResourcesSection(world, world.getChunkStore(), site.x, site.y, site.z, site.type,
                site.turn, site.type.getBench(), before, window.getExtraResourcesSection());
        crafting.setBench(world.getChunkStore(), site.x, site.y, site.z, site.type);
        try {
            if (!crafting.startTierUpgrade(player, store, window)) return false;
            crafting.tick(player, store, next.getTimeSeconds() + 1);
            return tier(world, site) > before;
        } finally {
            crafting.clearBench(player, store);
        }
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

    /** Puts the bar down and says what can be made of it, or without any, of what needs none. */
    private void lay(PlayerRef playerRef, World world, Site site, String bar, Ref<EntityStore> player,
                     Store<EntityStore> store, Consumer<String> send) {
        final Player self = store.getComponent(player, Player.getComponentType());
        if (self == null) return;
        final List<CraftingRecipe> recipes = recipes(site);
        recipes.removeIf(recipe -> bar == null ? metalOf(recipe) != null : !takes(recipe, bar));
        final int tier = tier(world, site);
        final BenchTierLevel level = site.type.getBench().getTierLevel(tier);
        final float saved = level != null ? level.getCraftingTimeReductionModifier() : 0;
        final Stock stock = stock(world, site, player, store);
        final boolean creative = self.getGameMode() == GameMode.Creative;
        final Work begun = begin(playerRef, world, site);
        begun.bar = bar;
        begun.choices = new ArrayList<>();
        final List<String> lines = bench(world, site, stock, creative, playerRef);
        lines.add("WORK lay " + recipes.size() + " "
                + (bar == null ? "{}" : HeldItems.describeLoose(Item.getAssetMap().getAsset(bar))));
        for (CraftingRecipe recipe : recipes) {
            final int number = begun.choices.size();
            // -1 a recipe you don't have yet, else the level the bench needs, 0 when it's good enough.
            final int lock = lock(recipe, tier, self, world);
            final int blows = AnvilMath.blows(recipe.getTimeSeconds(), saved);
            final Item made = itemOf(recipe.getPrimaryOutput());
            final List<String> parts = new ArrayList<>();
            boolean can = lock == 0;
            for (MaterialQuantity input : recipe.getInput())
                can &= part(number, input, stock.from, creative, playerRef, parts);
            begun.choices.add(new Choice(recipe, blows, can));
            lines.add("WORK item " + number + " " + blows + " " + (can ? 1 : 0) + " " + lock + " "
                    + HeldItems.describeLoose(made));
            lines.add("WORK name " + number + " " + nameOf(made, playerRef));
            lines.addAll(parts);
        }
        work = begun;
        send.accept(String.join("\n", lines));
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
        if (work == null || work.choices == null) {
            work = null;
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
        if (work == null || (work.picked < 0 && work.upgrade == 0)) {
            send.accept(work == null ? "WORK none" : "WORK picked -1");
            return;
        }
        final long now = System.nanoTime();
        if (work.struck > 0 && now - work.struckAt < BETWEEN) return;
        work.struckAt = now;
        final int blows = work.upgrade > 0 ? work.upgrade : work.choices.get(work.picked).blows;
        final Site site = work.site;
        final double[] bar = site.bar;
        sound(SoundEvent.getAssetMap().getIndexOrDefault(CLANG, 0), bar, store);
        if (ParticleSystem.getAssetMap().getAsset(SPARKS) != null)
            ParticleUtil.spawnParticleEffect(SPARKS, new Vector3d(bar[0], bar[1] + 0.1, bar[2]), store);
        if (++work.struck < blows) {
            send.accept("WORK blow " + work.struck + " " + blows);
            return;
        }
        if (work.upgrade > 0) {
            work = null;
            // Hytale plays its own sound for it.
            send.accept(makeBetter(world, site, player, store) ? "WORK done -1" : "WORK failed -1");
            return;
        }
        final Choice choice = work.choices.get(work.picked);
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
        final ItemContainer from = stock(world, site, player, store).from;
        crafting.setBench(world.getChunkStore(), site.x, site.y, site.z, site.type);
        try {
            return crafting.craftItem(player, store, recipe, 1, from);
        } finally {
            crafting.clearBench(player, store);
        }
    }
}
