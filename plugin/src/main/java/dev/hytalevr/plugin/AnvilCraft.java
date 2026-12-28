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
import com.hypixel.hytale.protocol.BenchType;
import com.hypixel.hytale.protocol.GameMode;
import com.hypixel.hytale.protocol.ItemResourceType;
import com.hypixel.hytale.server.core.asset.type.blocktype.config.BlockType;
import com.hypixel.hytale.server.core.asset.type.blocktype.config.bench.Bench;
import com.hypixel.hytale.server.core.asset.type.blocktype.config.bench.BenchTierLevel;
import com.hypixel.hytale.server.core.asset.type.blocktype.config.bench.BenchUpgradeRequirement;
import com.hypixel.hytale.server.core.asset.type.blocktype.config.bench.CraftingBench;
import com.hypixel.hytale.server.core.asset.type.item.config.CraftingRecipe;
import com.hypixel.hytale.server.core.asset.type.item.config.Item;
import com.hypixel.hytale.server.core.entity.entities.Player;
import com.hypixel.hytale.server.core.entity.entities.player.windows.MaterialExtraResourcesSection;
import com.hypixel.hytale.server.core.inventory.InventoryComponent;
import com.hypixel.hytale.server.core.inventory.ItemStack;
import com.hypixel.hytale.server.core.inventory.MaterialQuantity;
import com.hypixel.hytale.server.core.inventory.container.CombinedItemContainer;
import com.hypixel.hytale.server.core.inventory.container.ItemContainer;
import com.hypixel.hytale.server.core.inventory.container.SimpleItemContainer;
import com.hypixel.hytale.server.core.modules.block.BlockModule;
import com.hypixel.hytale.server.core.modules.i18n.I18nModule;
import com.hypixel.hytale.server.core.universe.PlayerRef;
import com.hypixel.hytale.server.core.universe.world.World;
import com.hypixel.hytale.server.core.universe.world.storage.EntityStore;
import com.hypixel.hytale.server.core.util.TargetUtil;
import java.util.ArrayList;
import java.util.Comparator;
import java.util.HashMap;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.Locale;
import java.util.UUID;
import java.util.concurrent.ConcurrentHashMap;
import java.util.function.Consumer;
import org.joml.Vector3d;

/**
 * Making things by hand at Hytale's benches: what to make is chosen from what the
 * bench works with (metals at the anvil, blocks at the Builder's Workbench, the
 * bench's own tabs elsewhere), and then it takes a blow of the hammer, or a chop,
 * shake or stir, for every second Hytale would take. Hytale's own crafting makes it
 * on the last one, with its rules for materials, recipes and bench levels; nothing
 * is used up before that. The bench itself is made better the same way. Benches that
 * work by themselves, like the furnace, are filled and emptied by hand (see
 * {@link BenchLoad}). For a player who crafts by hand Hytale's own menus for all of
 * these stay shut (see {@link AnvilMenu}).
 */
final class AnvilCraft {
    private static final String METAL = "Metal_Bars";
    /** Blows closer together than this are one, in nanoseconds. */
    private static final long BETWEEN = 150_000_000L;
    /** The most of one thing made at once. */
    private static final int MOST = 100;

    private record Choice(CraftingRecipe recipe, int blows, int most) {}

    /**
     * What the recipes are sorted by, and those that go with it. metal: the bar
     * they take. block: the one they shape. have: how many of either; -1 for a group
     * that isn't something you have.
     */
    private record Group(String name, Item shown, String metal, String block, int have, List<CraftingRecipe> recipes) {}

    /** What's being made, from the first grip until it's given up. */
    private static final class Work {
        UUID player;
        World world;
        HandBench site;
        /** What to choose from first; empty at a bench that works by itself. */
        List<Group> groups = List.of();
        Group group;
        /** What to choose from then, once a group is. */
        List<Choice> choices;
        int picked = -1, struck, amount = 1;
        /** The bench itself is being made better, in this many blows; 0 when it isn't. */
        int upgrade;
        long struckAt;
        /** The furnace or the like being filled and emptied. */
        BenchLoad load;
    }

    /** How long a player still counts as crafting by hand after their mod last asked. */
    private static final long BY_HAND = 3_000_000_000L;
    private static final Map<UUID, Long> LAST_ASKED = new ConcurrentHashMap<>();

    private Work work;

    /** Whether this bench keeps its menu shut for this player, since they craft at it by hand. */
    static boolean byHand(UUID player, BlockType type) {
        final Long asked = LAST_ASKED.get(player);
        return asked != null && System.nanoTime() - asked < BY_HAND && HandBench.wayOf(type) != null;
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
        final HandBench site = HandBench.find(world, eye, RayMath.normalize(way.x, way.y, way.z),
                work != null ? work.site : null, work != null && work.struck > 0);
        if (message.step() == CraftMessage.Step.STOP) LAST_ASKED.remove(playerRef.getUuid());
        else LAST_ASKED.put(playerRef.getUuid(), System.nanoTime());
        if (work != null && (site == null || work.world != world || !work.player.equals(playerRef.getUuid())
                || !work.site.same(site))) {
            work = null;
            send.accept("WORK none");
        }
        if (work != null) {
            // Its block changes as it starts, stops and gets better.
            work.site = site;
            if (work.load != null) work.load.at(site);
        }
        switch (message.step()) {
            case LOOK -> {
                final double[] serverLook = RayMath.normalize(way.x, way.y, way.z);
                final AxisMapping axes = serverLook != null ? HeadCheck.AXES.note(message.look(), serverLook) : null;
                if (axes != null) send.accept("ANVIL " + message.id() + where(site, eye, axes, player, store));
                if (work != null && work.load != null) work.load.refresh(playerRef, player, store, send);
            }
            case OPEN -> open(playerRef, world, site, player, store, send);
            case LAY -> {
                if (work != null && work.load != null) {
                    work.load.lay(playerRef, player, store, send);
                    return;
                }
                final String bar = barIn(player, store, site);
                if (bar == null) stop(send);
                else openWith(playerRef, world, site, bar, player, store, send);
            }
            case PICK -> {
                if (work == null || work.choices != null) pick(message.choice(), send);
                else if (message.choice() >= 0 && message.choice() < work.groups.size())
                    show(playerRef, work.groups.get(message.choice()), player, store, send);
            }
            case BACK -> back(playerRef, world, site, player, store, send);
            case AMOUNT -> {
                if (work == null || work.picked < 0 || work.struck > 0) return;
                final int most = work.choices.get(work.picked).most;
                work.amount = AnvilMath.amount(work.amount, most);
                send.accept("WORK amount " + work.amount + " " + most);
            }
            case UPGRADE -> upgrade(world, player, store, send);
            case BLOW -> blow(playerRef, world, player, store, send);
            case AGAIN -> again(playerRef, world, site, player, store, send);
            case PUT, TAKE, LIGHT -> {
                if (work != null && work.load != null)
                    work.load.move(message.step(), message.choice(), playerRef, player, store, send);
            }
            case STOP -> work = null;
        }
    }

    private void stop(Consumer<String> send) {
        work = null;
        send.accept("WORK none");
    }

    /**
     * " flags" (1 a bench, 2 the held item goes on it, 4 it works by itself), the
     * place of the work from the eye, the bench's front and length, the room it takes
     * around that place, how far to the side things float there, and the sign's word.
     */
    private static String where(HandBench site, double[] eye, AxisMapping axes, Ref<EntityStore> player,
                                Store<EntityStore> store) {
        if (site == null) return " 0 0 0 0 0 0 0 0 0 0";
        final int quarters = site.quarters();
        final AnvilMath.Spot spot = site.spot();
        final double[] from = axes.apply(new double[] {site.at()[0] - eye[0], site.at()[1] - eye[1], site.at()[2] - eye[2]});
        final double[] front = axes.apply(AnvilMath.turn(AnvilMath.FRONT, quarters));
        final double[] along = axes.apply(AnvilMath.turn(AnvilMath.ALONG, quarters));
        final boolean goes = site.loads() ? BenchLoad.goesIn(site, SwingHandler.heldItem(player, store))
                : barIn(player, store, site) != null;
        // Beside the forge, what floats keeps clear of where you hammer.
        final double shift = spot.x1() > -spot.x0() + 0.5 ? 0.4 : 0;
        return String.format(Locale.ROOT, " %d %.4f %.4f %.4f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.2f %s",
                1 | (goes ? 2 : 0) | (site.loads() ? 4 : 0), from[0], from[1], from[2], front[0], front[1], front[2],
                along[0], along[1], along[2], spot.x0(), spot.x1(), spot.z0(), spot.z1(), spot.tall(), shift,
                site.way().verb());
    }

    /** The id of the metal bar in the player's hand, if the bench sorts what it makes by metal and has something of it. */
    private static String barIn(Ref<EntityStore> player, Store<EntityStore> store, HandBench site) {
        final ItemStack held = SwingHandler.heldItem(player, store);
        if (site == null || ItemStack.isEmpty(held) || !isMetal(held.getItem())) return null;
        final List<CraftingRecipe> recipes = CraftingPlugin.getBenchRecipes(site.bench());
        if (!byMetal(recipes)) return null;
        for (CraftingRecipe recipe : recipes) if (takes(recipe, held.getItemId())) return held.getItemId();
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

    /** Whether a bench is a smith's: most of what it makes takes a metal bar. */
    private static boolean byMetal(List<CraftingRecipe> recipes) {
        int metal = 0;
        for (CraftingRecipe recipe : recipes) if (recipe.getInput() != null && metalOf(recipe) != null) metal++;
        return metal * 10 > recipes.size() * 6;
    }

    private static List<CraftingRecipe> recipes(HandBench site) {
        final List<CraftingRecipe> recipes = new ArrayList<>();
        for (CraftingRecipe recipe : CraftingPlugin.getBenchRecipes(site.bench()))
            if (recipe.getInput() != null && itemOf(recipe.getPrimaryOutput()) != null) recipes.add(recipe);
        // The same order for every group.
        recipes.sort(Comparator.comparing(recipe -> recipe.getPrimaryOutput().getItemId()));
        return recipes;
    }

    /** Begins with the held bar, or shows every group there is, metals you have none of too. */
    private void open(PlayerRef playerRef, World world, HandBench site, Ref<EntityStore> player, Store<EntityStore> store,
                      Consumer<String> send) {
        if (site != null && site.loads()) {
            work = begin(playerRef, world, site);
            work.load = new BenchLoad(world, site);
            work.load.show(playerRef, player, store, send);
            return;
        }
        openWith(playerRef, world, site, barIn(player, store, site), player, store, send);
    }

    /** bar: the metal to go straight to the things made of, or null. */
    private void openWith(PlayerRef playerRef, World world, HandBench site, String bar, Ref<EntityStore> player,
                          Store<EntityStore> store, Consumer<String> send) {
        final Player self = store.getComponent(player, Player.getComponentType());
        if (site == null || self == null) {
            stop(send);
            return;
        }
        final Stock stock = stock(world, site, player, store);
        work = begin(playerRef, world, site);
        work.groups = groups(site, stock, playerRef);
        if (bar != null)
            for (Group group : work.groups)
                if (bar.equals(group.metal)) {
                    show(playerRef, group, player, store, send);
                    return;
                }
        if (work.groups.size() == 1) {
            show(playerRef, work.groups.get(0), player, store, send);
            return;
        }
        final boolean creative = self.getGameMode() == GameMode.Creative;
        final List<String> lines = bench(world, site, stock, creative, playerRef);
        lines.addAll(way(site, site.way().motion(), work.groups));
        lines.add("WORK metals " + work.groups.size());
        for (int i = 0; i < work.groups.size(); i++) {
            final Group group = work.groups.get(i);
            lines.add("WORK item " + i + " 1 " + (creative || group.have != 0 ? 1 : 0) + " 0 "
                    + HeldItems.describeLoose(group.shown));
            lines.add("WORK name " + i + " " + group.name + (group.have < 0 || creative ? "" : " (" + group.have + ")"));
        }
        send.accept(joined(lines));
    }

    /** How the work goes there and what there is to choose from, and then what's in the hand for it. */
    private static List<String> way(HandBench site, HandBench.Motion motion, List<Group> groups) {
        final boolean metals = groups.stream().anyMatch(group -> group.metal != null);
        final List<String> lines = new ArrayList<>();
        final Item tool = site.tool(motion);
        if (tool != null) lines.add("WORK hammer " + HeldItems.describeLoose(tool));
        lines.add( "WORK way " + motion.word + " "
                + (groups.size() == 1 ? "-" : metals ? "METALS" : site.bench().getType() == BenchType.StructuralCrafting ? "BLOCKS" : "KINDS") + " "
                + site.way().things());
        return lines;
    }

    /** A smith's bench by metal, one that shapes blocks by those you have, and the rest by the bench's own tabs. */
    private static List<Group> groups(HandBench site, Stock stock, PlayerRef playerRef) {
        final List<CraftingRecipe> recipes = recipes(site);
        final List<Group> groups = new ArrayList<>();
        if (site.bench().getType() == BenchType.StructuralCrafting) {
            final Map<String, Group> blocks = new LinkedHashMap<>();
            stock.own.forEach((slot, stack) -> {
                if (ItemStack.isEmpty(stack) || blocks.containsKey(stack.getItemId())) return;
                final List<CraftingRecipe> fit = new ArrayList<>();
                for (CraftingRecipe recipe : recipes)
                    if (recipe.getInput().length == 1 && CraftingManager.matches(recipe.getInput()[0], stack)) fit.add(recipe);
                if (!fit.isEmpty())
                    blocks.put(stack.getItemId(), new Group(nameOf(stack.getItem(), playerRef), stack.getItem(), null,
                            stack.getItemId(), count(stock.own, stack.getItemId()), fit));
            });
            groups.addAll(blocks.values());
        } else if (byMetal(recipes)) {
            final Map<String, Group> metals = new HashMap<>();
            final List<CraftingRecipe> plain = new ArrayList<>();
            for (CraftingRecipe recipe : recipes) {
                final String bar = metalOf(recipe);
                if (bar == null) plain.add(recipe);
                else metals.computeIfAbsent(bar, id -> {
                    final Item shown = Item.getAssetMap().getAsset(id);
                    return new Group(nameOf(shown, playerRef), shown, id, null, count(stock.from, id), new ArrayList<>());
                }).recipes.add(recipe);
            }
            groups.addAll(metals.values());
            groups.sort(Comparator.comparingInt((Group group) -> group.shown.getItemLevel()).thenComparing(Group::metal));
            if (!plain.isEmpty()) groups.add(new Group("Without metal", itemOf(plain.get(0).getPrimaryOutput()), null, null, -1, plain));
        } else {
            final List<CraftingRecipe> left = new ArrayList<>(recipes);
            if (site.bench() instanceof CraftingBench tabs && tabs.getCategories() != null)
                for (CraftingBench.BenchCategory tab : tabs.getCategories()) {
                    final List<CraftingRecipe> in = new ArrayList<>();
                    for (CraftingRecipe recipe : recipes) if (isIn(recipe, site.bench().getId(), tab.getId())) in.add(recipe);
                    if (in.isEmpty()) continue;
                    left.removeAll(in);
                    groups.add(new Group(tab.getName() == null ? tab.getId() : words(tab.getName(), tab.getId(), playerRef),
                            itemOf(in.get(0).getPrimaryOutput()), null, null, -1, in));
                }
            if (!left.isEmpty()) groups.add(new Group("Other", itemOf(left.get(0).getPrimaryOutput()), null, null, -1, left));
        }
        return groups;
    }

    private static boolean isIn(CraftingRecipe recipe, String bench, String tab) {
        for (BenchRequirement need : recipe.getBenchRequirement())
            if (bench.equals(need.id) && need.categories != null)
                for (String category : need.categories) if (category.equals(tab)) return true;
        return false;
    }

    private static int count(ItemContainer from, String id) {
        final int[] there = {0};
        from.forEach((slot, stack) -> {
            if (!ItemStack.isEmpty(stack) && id.equals(stack.getItemId())) there[0] += stack.getQuantity();
        });
        return there[0];
    }

    private static Work begin(PlayerRef playerRef, World world, HandBench site) {
        final Work begun = new Work();
        begun.player = playerRef.getUuid();
        begun.world = world;
        begun.site = site;
        return begun;
    }

    /** From the work to what to make, from that to the groups, and from those to nothing. */
    private void back(PlayerRef playerRef, World world, HandBench site, Ref<EntityStore> player, Store<EntityStore> store,
                      Consumer<String> send) {
        if (work != null && work.picked >= 0 && work.struck == 0) pick(-1, send);
        else if (work != null && (work.upgrade > 0 || (work.choices != null && work.groups.size() > 1)))
            open0(playerRef, world, site, player, store, send);
        else stop(send);
    }

    /** What there is to choose from first, whatever's in your hand. */
    private void open0(PlayerRef playerRef, World world, HandBench site, Ref<EntityStore> player, Store<EntityStore> store,
                       Consumer<String> send) {
        if (site.loads()) open(playerRef, world, site, player, store, send);
        else openWith(playerRef, world, site, null, player, store, send);
    }

    /** After something's made: the same once more if there's enough, or else a choice of what there is now. */
    private void again(PlayerRef playerRef, World world, HandBench site, Ref<EntityStore> player,
                       Store<EntityStore> store, Consumer<String> send) {
        if (work == null || site == null) {
            stop(send);
            return;
        }
        if (work.group == null) {
            open0(playerRef, world, site, player, store, send);
            return;
        }
        final CraftingRecipe last = work.picked >= 0 ? work.choices.get(work.picked).recipe : null;
        final int amount = work.amount;
        final Group before = work.group;
        if (before.block != null && count(stock(world, site, player, store).own, before.block) == 0) {
            openWith(playerRef, world, site, null, player, store, send);
            return;
        }
        show(playerRef, before, player, store, send);
        for (int i = 0; i < work.choices.size(); i++) {
            final Choice choice = work.choices.get(i);
            if (choice.recipe != last || choice.most <= 0) continue;
            pick(i, send);
            work.amount = Math.min(amount, choice.most);
            send.accept("WORK amount " + work.amount + " " + choice.most);
        }
    }

    /** All of them as one, each item's description only once: "WORK look n json" first, and "@n" for it after that. */
    static String joined(List<String> lines) {
        final Map<String, Integer> looks = new HashMap<>();
        final StringBuilder all = new StringBuilder();
        for (String line : lines) {
            final int from = line.indexOf('{');
            final String json = from < 0 ? "" : line.substring(from);
            if (json.length() <= 2) {
                all.append(line).append('\n');
                continue;
            }
            Integer number = looks.get(json);
            if (number == null) {
                number = looks.size();
                looks.put(json, number);
                all.append("WORK look ").append(number).append(' ').append(json).append('\n');
            }
            all.append(line, 0, from).append('@').append(number).append('\n');
        }
        return all.substring(0, Math.max(all.length() - 1, 0));
    }

    /** What the bench may take, what of it is your own, and how many chests around it count. */
    private record Stock(ItemContainer from, ItemContainer own, int chests) {}

    private static Stock stock(World world, HandBench site, Ref<EntityStore> player, Store<EntityStore> store) {
        final MaterialExtraResourcesSection near = new MaterialExtraResourcesSection();
        final int chests = CraftingManager.feedExtraResourcesSection(world, world.getChunkStore(), site.x(), site.y(),
                site.z(), site.type(), site.turn(), site.bench(), site.tier(world), near);
        final ItemContainer own = InventoryComponent.getCombined(store, player, InventoryComponent.BACKPACK_STORAGE_HOTBAR);
        return new Stock(new CombinedItemContainer(own, near.getItemContainer()), own, chests);
    }

    /** The lines about the bench itself, for one that works by itself too. */
    static List<String> bench(World world, HandBench site, Ref<EntityStore> player, Store<EntityStore> store,
                              PlayerRef playerRef) {
        final Player self = store.getComponent(player, Player.getComponentType());
        return bench(world, site, stock(world, site, player, store),
                self != null && self.getGameMode() == GameMode.Creative, playerRef);
    }

    /** The bench's name, level and chests, and what the next level takes. */
    private static List<String> bench(World world, HandBench site, Stock stock, boolean creative, PlayerRef playerRef) {
        final int tier = site.tier(world);
        final Bench bench = site.bench();
        int most = Math.max(tier, 1);
        while (most < 20 && takes(bench.getUpgradeRequirement(most))) most++;
        final List<String> parts = new ArrayList<>();
        boolean can = tier < most;
        if (can)
            for (MaterialQuantity input : bench.getUpgradeRequirement(tier).getInput())
                can &= part(-1, input, stock.from, creative, playerRef, parts);
        final Item block = site.type().getItem();
        final List<String> lines = new ArrayList<>();
        lines.add("WORK bench " + tier + " " + most + " " + stock.chests + " " + (can ? 1 : 0) + " "
                + nameOf(block, playerRef));
        lines.addAll(parts);
        return lines;
    }

    private static boolean takes(BenchUpgradeRequirement next) {
        return next != null && next.getInput() != null && next.getInput().length > 0;
    }

    /** Adds a line for a material, with how many there are and are needed. Whether there's enough. */
    private static boolean part(int number, MaterialQuantity input, ItemContainer from, boolean creative,
                                PlayerRef playerRef, List<String> lines) {
        return part(number, input, from.countRemovableMaterial(input), null, from, creative, playerRef, lines);
    }

    /** exactly: the item it is, when it isn't just any that would do. */
    private static boolean part(int number, MaterialQuantity input, int there, Item exactly, ItemContainer from,
                                boolean creative, PlayerRef playerRef, List<String> lines) {
        final int need = input.getQuantity();
        final int have = creative ? Math.max(there, need) : there;
        final Item shown = exactly != null ? exactly : example(input, from);
        String name = shown != null ? nameOf(shown, playerRef) : "?";
        if (exactly == null && input.getItemId() == null && input.getResourceTypeId() != null)
            name = words("server.resourceType." + input.getResourceTypeId() + ".name",
                    input.getResourceTypeId().replace('_', ' '), playerRef);
        lines.add("WORK part " + number + " " + have + " " + need + " " + name + "\t"
                + (shown != null ? HeldItems.describeLoose(shown) : ""));
        return have >= need;
    }

    static String nameOf(Item item, PlayerRef playerRef) {
        return OffHand.name(new ItemStack(item.getId()), playerRef).replaceAll("\\p{Cntrl}", " ");
    }

    private static String words(String key, String otherwise, PlayerRef playerRef) {
        final I18nModule module = I18nModule.get();
        final String said = module == null ? null : module.getMessage(playerRef.getLanguage(), key);
        return said == null || said.isBlank() || said.equals(key) ? otherwise : said.replaceAll("\\p{Cntrl}", " ");
    }

    /** Puts the bench itself under the hammer, when there's enough to make it better. */
    private void upgrade(World world, Ref<EntityStore> player, Store<EntityStore> store, Consumer<String> send) {
        final Player self = store.getComponent(player, Player.getComponentType());
        if (work == null || self == null || !canUpgrade(world, work.site, self, player, store)) {
            send.accept("WORK none");
            work = null;
            return;
        }
        final BenchUpgradeRequirement next = work.site.bench().getUpgradeRequirement(work.site.tier(world));
        work.load = null;
        work.group = null;
        work.choices = null;
        work.picked = -1;
        work.struck = 0;
        work.upgrade = Math.max(AnvilMath.blows(next.getTimeSeconds(), 0), 3);
        final List<String> lines = way(work.site, HandBench.Motion.HAMMER, work.groups);
        lines.add("WORK upgrade " + work.upgrade);
        send.accept(joined(lines));
    }

    private static boolean canUpgrade(World world, HandBench site, Player self, Ref<EntityStore> player,
                                      Store<EntityStore> store) {
        final BenchUpgradeRequirement next = site.bench().getUpgradeRequirement(site.tier(world));
        if (!takes(next)) return false;
        if (self.getGameMode() == GameMode.Creative) return true;
        final ItemContainer from = stock(world, site, player, store).from;
        for (MaterialQuantity input : next.getInput())
            if (from.countRemovableMaterial(input) < input.getQuantity()) return false;
        return true;
    }

    /** Hytale's own upgrade, as if it had been asked for on the bench's screen and its time had passed. */
    private static boolean makeBetter(World world, HandBench site, Ref<EntityStore> player, Store<EntityStore> store) {
        final CraftingManager crafting = store.getComponent(player, CraftingManager.getComponentType());
        final BenchBlock block = BlockModule.getComponent(BenchBlock.getComponentType(), world, site.x(), site.y(), site.z());
        if (crafting == null || block == null || crafting.hasBenchSet()) return false;
        final int before = block.getTierLevel();
        final BenchUpgradeRequirement next = site.bench().getUpgradeRequirement(before);
        if (!takes(next)) return false;
        final SimpleCraftingWindow window = new SimpleCraftingWindow(world.getChunkStore(), site.x(), site.y(), site.z(),
                site.turn(), site.type(), block);
        CraftingManager.feedExtraResourcesSection(world, world.getChunkStore(), site.x(), site.y(), site.z(), site.type(),
                site.turn(), site.bench(), before, window.getExtraResourcesSection());
        crafting.setBench(world.getChunkStore(), site.x(), site.y(), site.z(), site.type());
        try {
            if (!crafting.startTierUpgrade(player, store, window)) return false;
            crafting.tick(player, store, next.getTimeSeconds() + 1);
            return site.tier(world) > before;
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

    /** Says what can be made of a group. */
    private void show(PlayerRef playerRef, Group group, Ref<EntityStore> player, Store<EntityStore> store,
                      Consumer<String> send) {
        final Player self = store.getComponent(player, Player.getComponentType());
        if (self == null) return;
        final World world = work.world;
        final HandBench site = work.site;
        final int tier = site.tier(world);
        final BenchTierLevel level = site.bench().getTierLevel(tier);
        final float saved = level != null ? level.getCraftingTimeReductionModifier() : 0;
        final Stock stock = stock(world, site, player, store);
        final boolean creative = self.getGameMode() == GameMode.Creative;
        work.group = group;
        work.choices = new ArrayList<>();
        work.picked = -1;
        work.struck = 0;
        work.amount = 1;
        work.upgrade = 0;
        final List<String> lines = bench(world, site, stock, creative, playerRef);
        lines.addAll(way(site, site.way().motion(), work.groups));
        final Item laid = group.metal != null || group.block != null ? group.shown : null;
        lines.add("WORK lay " + group.recipes.size() + " " + (laid == null ? "{}" : HeldItems.describeLoose(laid)));
        for (CraftingRecipe recipe : group.recipes) {
            final int number = work.choices.size();
            // -1 a recipe you don't have yet, else the level the bench needs, 0 when it's good enough.
            final int lock = lock(recipe, site.bench().getId(), tier, self, world);
            final int blows = AnvilMath.blows(recipe.getTimeSeconds(), saved);
            final Item made = itemOf(recipe.getPrimaryOutput());
            final List<String> parts = new ArrayList<>();
            int most = MOST;
            for (MaterialQuantity input : recipe.getInput()) {
                final int need = Math.max(input.getQuantity(), 1);
                final int have = group.block != null ? count(stock.own, group.block) : stock.from.countRemovableMaterial(input);
                part(number, input, have, group.block != null ? group.shown : null, stock.from, creative, playerRef, parts);
                if (!creative) most = Math.min(most, have / need);
            }
            if (lock != 0) most = 0;
            work.choices.add(new Choice(recipe, blows, most));
            lines.add("WORK item " + number + " " + blows + " " + (most > 0 ? 1 : 0) + " " + lock + " "
                    + HeldItems.describeLoose(made));
            final int each = recipe.getPrimaryOutput().getQuantity();
            lines.add("WORK name " + number + " " + nameOf(made, playerRef) + (each > 1 ? " (" + each + ")" : ""));
            lines.addAll(parts);
        }
        send.accept(joined(lines));
    }

    private static int lock(CraftingRecipe recipe, String benchId, int tier, Player player, World world) {
        final String made = recipe.getPrimaryOutput().getItemId();
        if (recipe.isKnowledgeRequired() && !player.getPlayerConfigData().getKnownRecipes().contains(made)) return -1;
        if (recipe.getRequiredMemoriesLevel() > 1
                && MemoriesPlugin.get().getMemoriesLevel(world.getGameplayConfig()) < recipe.getRequiredMemoriesLevel())
            return -1;
        if (!recipe.isRestrictedByBenchTierLevel(benchId, tier)) return 0;
        int needed = 0;
        for (BenchRequirement bench : recipe.getBenchRequirement())
            if (benchId.equals(bench.id)) needed = Math.max(needed, bench.requiredTierLevel);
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
            stop(send);
            return;
        }
        final boolean can = choice >= 0 && choice < work.choices.size() && work.choices.get(choice).most > 0;
        work.picked = can ? choice : -1;
        work.struck = 0;
        work.amount = 1;
        send.accept("WORK picked " + work.picked
                + (can ? "\nWORK amount 1 " + work.choices.get(choice).most : ""));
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
        final HandBench site = work.site;
        final HandBench.Motion motion = work.upgrade > 0 ? HandBench.Motion.HAMMER : site.way().motion();
        if (motion == HandBench.Motion.HAMMER || motion == HandBench.Motion.CHOP) site.struck(store);
        if (++work.struck < blows) {
            send.accept("WORK blow " + work.struck + " " + blows);
            return;
        }
        work.struck = 0;
        if (work.upgrade > 0) {
            work.upgrade = 0;
            // Hytale plays its own sound for it.
            if (makeBetter(world, site, player, store)) send.accept("WORK done -1");
            else stop(send);
            return;
        }
        if (craft(world, work, player, store)) {
            site.sound(site.bench().getCompletedSoundEventIndex(), store);
            send.accept("WORK done " + work.picked);
        } else {
            // Something changed meanwhile, such as the materials: choose again from what there is now.
            send.accept("WORK failed " + work.picked);
            show(playerRef, work.group, player, store, send);
        }
    }

    /** Hytale's own crafting, as if its bench screen had been opened for just this. */
    private static boolean craft(World world, Work work, Ref<EntityStore> player, Store<EntityStore> store) {
        final HandBench site = work.site;
        final CraftingRecipe recipe = work.choices.get(work.picked).recipe;
        final CraftingManager crafting = store.getComponent(player, CraftingManager.getComponentType());
        final Player self = store.getComponent(player, Player.getComponentType());
        if (crafting == null || self == null || crafting.hasBenchSet()) return false;
        final Stock stock = stock(world, site, player, store);
        ItemContainer from = stock.from;
        final boolean shapes = work.group.block != null && self.getGameMode() != GameMode.Creative;
        if (shapes) {
            // Only of the block you chose, though others may do: it's set apart, as in the bench's own screen.
            final ItemStack taken = new ItemStack(work.group.block, recipe.getInput()[0].getQuantity() * work.amount);
            from = new SimpleItemContainer((short) 9);
            if (!stock.own.canRemoveItemStack(taken) || !from.canAddItemStack(taken)
                    || !stock.own.removeItemStack(taken).succeeded()) return false;
            from.addItemStack(taken);
        }
        crafting.setBench(world.getChunkStore(), site.x(), site.y(), site.z(), site.type());
        try {
            return crafting.craftItem(player, store, recipe, work.amount, from);
        } finally {
            crafting.clearBench(player, store);
            if (shapes) SimpleItemContainer.addOrDropItemStacks(store, player, stock.own, from.removeAllItemStacks());
        }
    }
}
