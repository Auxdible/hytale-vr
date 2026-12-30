package dev.hytalevr.plugin;

import com.hypixel.hytale.builtin.adventure.memories.MemoriesGameplayConfig;
import com.hypixel.hytale.builtin.adventure.memories.MemoriesPlugin;
import com.hypixel.hytale.builtin.adventure.memories.component.PlayerMemories;
import com.hypixel.hytale.builtin.adventure.memories.memories.Memory;
import com.hypixel.hytale.builtin.adventure.memories.memories.npc.NPCMemory;
import com.hypixel.hytale.builtin.crafting.CraftingPlugin;
import com.hypixel.hytale.builtin.crafting.component.CraftingManager;
import com.hypixel.hytale.component.Ref;
import com.hypixel.hytale.component.Store;
import com.hypixel.hytale.protocol.GameMode;
import com.hypixel.hytale.protocol.SoundCategory;
import com.hypixel.hytale.server.core.Message;
import com.hypixel.hytale.server.core.asset.type.item.config.CraftingRecipe;
import com.hypixel.hytale.server.core.asset.type.item.config.FieldcraftCategory;
import com.hypixel.hytale.server.core.asset.type.item.config.Item;
import com.hypixel.hytale.server.core.asset.type.item.config.ItemCategory;
import com.hypixel.hytale.server.core.asset.type.item.config.ItemQuality;
import com.hypixel.hytale.server.core.asset.type.soundevent.config.SoundEvent;
import com.hypixel.hytale.server.core.entity.entities.Player;
import com.hypixel.hytale.server.core.inventory.InventoryComponent;
import com.hypixel.hytale.server.core.inventory.ItemStack;
import com.hypixel.hytale.server.core.inventory.MaterialQuantity;
import com.hypixel.hytale.server.core.inventory.container.ItemContainer;
import com.hypixel.hytale.server.core.universe.PlayerRef;
import com.hypixel.hytale.server.core.universe.world.SoundUtil;
import com.hypixel.hytale.server.core.universe.world.World;
import com.hypixel.hytale.server.core.universe.world.storage.EntityStore;
import java.util.ArrayList;
import java.util.Collection;
import java.util.Comparator;
import java.util.HashMap;
import java.util.HashSet;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.function.Consumer;
import java.util.function.ToIntFunction;

/**
 * The rest of Hytale's inventory screen, on the backpack's other pages: what
 * the player can make without a bench, their memories and, in Creative, every
 * item. Says what's on the page the mod turned to, and makes or gives what's
 * chosen there by the same calls as Hytale's own screen.
 */
final class PackShelf {
    static final int BAG = 0, CRAFT = 1, MEMORIES = 2, ITEMS = 3;
    /** How many things the mod shows at a time: 5 rows of 6. */
    static final int PAGE = 30;
    /** Hytale's name for what's made without a bench. */
    private static final String BENCH = "Fieldcraft";
    private static final long AGAIN = 1_000_000_000L;

    private record Tab(String name, List<Item> items) {}

    private int which = BAG, tab, page;
    /** The words a thing's name must have to be shown, or "". */
    private String search = "";
    private boolean turned;
    private long at;
    private List<String> told = List.of();
    /** What's on the page, by place: a recipe or an item. */
    private final List<CraftingRecipe> recipes = new ArrayList<>();
    private final List<Item> items = new ArrayList<>();
    /** Creative's categories, once they're asked for, and an item to stand for each kind of material. */
    private List<Tab> library;
    private final Map<String, Item> kinds = new HashMap<>();

    /** The pages there are for this player, a bit for each. */
    static int pages(Ref<EntityStore> player, Store<EntityStore> store) {
        int pages = 1 << BAG;
        if (!FieldcraftCategory.getAssetMap().getAssetMap().isEmpty()) pages |= 1 << CRAFT;
        if (MemoriesPlugin.get() != null && store.getComponent(player, PlayerMemories.getComponentType()) != null)
            pages |= 1 << MEMORIES;
        if (isCreative(player, store)) pages |= 1 << ITEMS;
        return pages;
    }

    private static boolean isCreative(Ref<EntityStore> player, Store<EntityStore> store) {
        final Player self = store.getComponent(player, Player.getComponentType());
        return self != null && self.getGameMode() == GameMode.Creative;
    }

    String turn(int which, int tab, int page) {
        this.which = which;
        this.tab = tab;
        this.page = page;
        turned = true;
        return "yes";
    }

    void search(String words) {
        if (words.equals(search)) return;
        search = words;
        page = 0;
        turned = true;
    }

    /** Sends what changed on the page. changed: something in the inventory did. */
    void tell(PlayerRef playerRef, Ref<EntityStore> player, Store<EntityStore> store, int pages, boolean changed,
              ToIntFunction<Item> keyOf, ToIntFunction<String> pictureOf, Consumer<String> send) {
        if (which != BAG && (which > ITEMS || (pages >> which & 1) == 0)) turn(BAG, 0, 0);
        final long now = System.nanoTime();
        // A page of recipes or memories may change by itself; Creative's items don't.
        if (!turned && (which == BAG || which == ITEMS || !changed && now - at < AGAIN)) return;
        at = now;
        turned = false;
        recipes.clear();
        items.clear();
        final List<String> lines = switch (which) {
            case CRAFT -> crafting(playerRef, player, store, keyOf);
            case MEMORIES -> memories(playerRef, player, store, pictureOf);
            case ITEMS -> library(playerRef, keyOf);
            default -> List.of("PACK shelf 0 0 0 0 1 0");
        };
        PackMessage.changes(told, lines).forEach(send);
        told = lines;
    }

    /** Begins a page: its tabs, and how many of all there are are on it. Returns where the first of them is in the list. */
    private int begin(List<String> lines, List<String> tabs, int all) {
        final int pages = Math.max(1, (all + PAGE - 1) / PAGE);
        page = Math.min(page, pages - 1);
        final int first = page * PAGE;
        lines.add("PACK shelf " + which + " " + tab + " " + tabs.size() + " " + page + " " + pages + " "
                + Math.min(all - first, PAGE));
        for (int i = 0; i < tabs.size(); i++) lines.add("PACK tab " + i + " " + tabs.get(i));
        return first;
    }

    private static void thing(List<String> lines, int place, int key, int count, boolean can, String name) {
        lines.add("PACK thing " + place + " " + key + " " + count + " " + (can ? 1 : 0) + " " + name);
    }

    private static String nameOf(Item item, PlayerRef playerRef) {
        final String name = ItemWords.say(item.getTranslationKey(), "", playerRef);
        return name.isEmpty() ? PackMessage.plainText(OffHandLine.nameFromId(item.getId())) : name;
    }

    // --- What's made without a bench ---

    private List<String> crafting(PlayerRef playerRef, Ref<EntityStore> player, Store<EntityStore> store,
                                  ToIntFunction<Item> keyOf) {
        final List<FieldcraftCategory> categories =
                new ArrayList<>(FieldcraftCategory.getAssetMap().getAssetMap().values());
        categories.sort(Comparator.comparingInt((FieldcraftCategory category) -> category.toPacket().order)
                .thenComparing(FieldcraftCategory::getId));
        tab = Math.min(tab, categories.size() - 1);
        final boolean found = !search.isEmpty();
        final Set<String> ids = new HashSet<>();
        for (int i = 0; i < categories.size(); i++) {
            if (!found && i != tab) continue;
            final Set<String> here = CraftingPlugin.getAvailableRecipesForCategory(BENCH, categories.get(i).getId());
            if (here != null) ids.addAll(here);
        }
        final List<CraftingRecipe> all = new ArrayList<>();
        for (String id : ids) {
            final CraftingRecipe recipe = CraftingRecipe.getAssetMap().getAsset(id);
            final Item made = recipe != null ? AnvilCraft.itemOf(recipe.getPrimaryOutput()) : null;
            if (made != null && (!found || PackMessage.finds(search, nameOf(made, playerRef)))) all.add(recipe);
        }
        // Always in the same place, whatever you have.
        all.sort(Comparator.comparing((CraftingRecipe recipe) -> recipe.getPrimaryOutput().getItemId())
                .thenComparing(CraftingRecipe::getId));
        final List<String> tabs = new ArrayList<>();
        // What's found is from all of them, side by side.
        if (!found) for (FieldcraftCategory category : categories)
            tabs.add(ItemWords.say(category.getName(), category.getId().replace('_', ' '), playerRef));
        final List<String> lines = new ArrayList<>();
        final int first = begin(lines, tabs, all.size());
        final boolean creative = isCreative(player, store);
        final ItemContainer from = materials(player, store);
        for (int i = first; i < Math.min(first + PAGE, all.size()); i++) {
            final CraftingRecipe recipe = all.get(i);
            final int place = recipes.size();
            recipes.add(recipe);
            final Item made = AnvilCraft.itemOf(recipe.getPrimaryOutput());
            final String lock = lock(recipe, player, store);
            final List<String> parts = new ArrayList<>();
            boolean enough = true;
            for (MaterialQuantity input : CraftingManager.getInputMaterials(recipe)) {
                final int need = input.getQuantity(), there = from.countRemovableMaterial(input);
                final int have = creative ? Math.max(there, need) : there;
                enough &= have >= need;
                final Item shown = input.getItemId() != null ? AnvilCraft.itemOf(input)
                        : input.getResourceTypeId() == null ? null
                        : kinds.computeIfAbsent(input.getResourceTypeId(), kind -> AnvilCraft.example(input, from));
                String name = shown != null ? nameOf(shown, playerRef) : "?";
                if (input.getItemId() == null && input.getResourceTypeId() != null)
                    name = ItemWords.say("server.resourceType." + input.getResourceTypeId() + ".name",
                            input.getResourceTypeId().replace('_', ' '), playerRef);
                parts.add("PACK part " + place + " " + parts.size() + " " + (shown != null ? keyOf.applyAsInt(shown) : 0)
                        + " " + have + " " + need + " " + name);
            }
            int count = 0;
            for (ItemStack stack : CraftingManager.getOutputItemStacks(recipe))
                if (made.getId().equals(stack.getItemId())) count += stack.getQuantity();
            thing(lines, place, keyOf.applyAsInt(made), Math.max(count, recipe.getPrimaryOutput().getQuantity()), enough && lock.isEmpty(), nameOf(made, playerRef));
            lines.addAll(parts);
            lines.add("PACK why " + place + " " + lock);
        }
        lines.add("PACK note " + (all.isEmpty() && found ? "Nothing found" : all.isEmpty() ? "Nothing to make here yet" : "Crafting\tTouch something to see what it"
                + " takes\tTrigger: make one. Hold it to make more"));
        return lines;
    }

    private static ItemContainer materials(Ref<EntityStore> player, Store<EntityStore> store) {
        return InventoryComponent.getCombined(store, player, InventoryComponent.BACKPACK_STORAGE_HOTBAR);
    }

    /** Why the player can't make something yet, whatever they carry, or "". */
    private static String lock(CraftingRecipe recipe, Ref<EntityStore> player, Store<EntityStore> store) {
        final Player self = store.getComponent(player, Player.getComponentType());
        if (recipe.isKnowledgeRequired() && (self == null
                || !self.getPlayerConfigData().getKnownRecipes().contains(recipe.getPrimaryOutput().getItemId())))
            return "Recipe not discovered";
        final int level = recipe.getRequiredMemoriesLevel();
        final World world = store.getExternalData().getWorld();
        return level > 1 && (MemoriesPlugin.get() == null
                || MemoriesPlugin.get().getMemoriesLevel(world.getGameplayConfig()) < level)
                ? "Needs memories level " + level : "";
    }

    /** Makes or gives what's at a place on the page, if it's still what the mod saw there. */
    String make(World world, Ref<EntityStore> player, Store<EntityStore> store, PackMessage message,
                Map<String, Integer> looks) {
        final int place = message.slot();
        final Item item = which == CRAFT && place < recipes.size()
                ? AnvilCraft.itemOf(recipes.get(place).getPrimaryOutput())
                : which == ITEMS && place < items.size() ? items.get(place) : null;
        if (item == null || !Integer.valueOf(message.key()).equals(looks.get(HeldItems.describeLoose(item)))) return "gone";
        if (which == ITEMS) return give(item, message.count(), player, store);
        final CraftingManager crafting = store.getComponent(player, CraftingManager.getComponentType());
        // With a bench of Hytale's open it would count as made there.
        if (crafting == null || crafting.hasBenchSet() || !lock(recipes.get(place), player, store).isEmpty()) return "no";
        if (!crafting.craftItem(player, store, recipes.get(place), Math.max(message.count(), 1), materials(player, store)))
            return "no";
        SoundUtil.playSoundEvent2d(player, SoundEvent.getAssetMap().getIndex("SFX_Player_Craft_Item_Inventory"),
                SoundCategory.UI, store);
        return "yes";
    }

    // --- Memories ---

    private List<String> memories(PlayerRef playerRef, Ref<EntityStore> player, Store<EntityStore> store,
                                  ToIntFunction<String> pictureOf) {
        final MemoriesPlugin plugin = MemoriesPlugin.get();
        final PlayerMemories mine = store.getComponent(player, PlayerMemories.getComponentType());
        final Set<Memory> carried = mine.getRecordedMemories(), restored = plugin.getRecordedMemories();
        final Map<String, Set<Memory>> all = plugin.getAllMemories();
        final List<String> categories = new ArrayList<>(all.keySet());
        categories.sort(Comparator.naturalOrder());
        tab = Math.min(tab, categories.size());
        final boolean found = !search.isEmpty();
        final List<String> tabs = new ArrayList<>();
        if (!found) {
            tabs.add("Carried");
            for (String category : categories) tabs.add(categoryName(category, playerRef));
        }
        final Collection<Memory> here;
        if (found) {
            here = new HashSet<>(carried);
            for (Set<Memory> category : all.values()) here.addAll(category);
            here.removeIf(memory -> !carried.contains(memory) && !restored.contains(memory)
                    || !PackMessage.finds(search, ItemWords.say(memory.getTitle(), memory.getId().replace('_', ' '), playerRef)));
        } else {
            here = tab == 0 ? carried : all.get(categories.get(tab - 1));
        }
        final List<Memory> shown = new ArrayList<>(here);
        shown.sort(Comparator.comparing(Memory::getId));
        final List<String> lines = new ArrayList<>();
        final int first = begin(lines, tabs, shown.size());
        for (int i = first; i < Math.min(first + PAGE, shown.size()); i++) {
            final Memory memory = shown.get(i);
            final boolean has = carried.contains(memory), known = has || restored.contains(memory);
            final int place = i - first;
            final String picture = known ? HeldItems.describePicture(memory.getIconPath()) : "";
            thing(lines, place, picture.isEmpty() ? 0 : pictureOf.applyAsInt(picture), 1, known,
                    known ? ItemWords.say(memory.getTitle(), memory.getId().replace('_', ' '), playerRef) : "???");
            final List<String> why = new ArrayList<>();
            if (known) {
                why.add(has ? "Carried, not restored yet" : "Restored");
                if (tab == 0)
                    for (String category : categories)
                        if (all.get(category).contains(memory)) why.add(categoryName(category, playerRef));
                if (memory instanceof NPCMemory met && has) why.add("Found in " + say(met.getLocationMessage(), playerRef));
                why.add(say(memory.getDescription(), playerRef));
            } else {
                why.add(say(memory.getUndiscoveredTooltipText(), playerRef));
            }
            why.removeIf(line -> line.isEmpty() || line.equals("Found in "));
            lines.add("PACK why " + place + " " + String.join("\t", why));
        }
        final int level = plugin.getMemoriesLevel(store.getExternalData().getWorld().getGameplayConfig());
        final MemoriesGameplayConfig config =
                MemoriesGameplayConfig.get(store.getExternalData().getWorld().getGameplayConfig());
        final int[] steps = config != null ? config.getMemoriesAmountPerLevel() : new int[0];
        String note;
        if (found) {
            note = shown.isEmpty() ? "Nothing found" : "Memories\tFound: " + shown.size();
        } else if (tab == 0) {
            int total = 0;
            for (Set<Memory> category : all.values()) total += category.size();
            note = "Memories\tCarried: " + carried.size() + " of " + mine.getMemoriesCapacity() + "\tRestored: "
                    + restored.size() + " of " + total + "\tLevel " + level
                    + (level - 1 < steps.length ? ", next at " + steps[level - 1] : "")
                    + "\tBring them to the Heart of Orbis in the Forgotten Temple to restore them";
        } else {
            note = tabs.get(tab) + "\tRestored: " + here.stream().filter(restored::contains).count() + " of " + here.size();
        }
        lines.add("PACK note " + note);
        return lines;
    }

    private static String categoryName(String category, PlayerRef playerRef) {
        return ItemWords.say("server.memories.categories." + category + ".title", category.replace('_', ' '), playerRef);
    }

    private static String say(Message message, PlayerRef playerRef) {
        if (message == null) return "";
        return message.getMessageId() != null ? ItemWords.say(message.getMessageId(), "", playerRef)
                : message.getRawText() != null ? PackMessage.plainText(message.getRawText()) : "";
    }

    // --- Creative's items ---

    private List<String> library(PlayerRef playerRef, ToIntFunction<Item> keyOf) {
        if (library == null) library = categories(playerRef);
        final List<String> lines = new ArrayList<>(), tabs = new ArrayList<>();
        tab = Math.max(0, Math.min(tab, library.size() - 1));
        final List<Item> all;
        if (search.isEmpty()) {
            for (Tab each : library) tabs.add(each.name);
            all = library.isEmpty() ? List.of() : library.get(tab).items;
        } else {
            // One item can be in several categories.
            final Set<Item> found = new LinkedHashSet<>();
            for (Tab each : library)
                for (Item item : each.items) if (PackMessage.finds(search, nameOf(item, playerRef))) found.add(item);
            all = new ArrayList<>(found);
        }
        final int first = begin(lines, tabs, all.size());
        for (int i = first; i < Math.min(first + PAGE, all.size()); i++) {
            thing(lines, items.size(), keyOf.applyAsInt(all.get(i)), 1, true, nameOf(all.get(i), playerRef));
            items.add(all.get(i));
        }
        lines.add("PACK note " + (all.isEmpty() ? "Nothing found" : "All items") + "\tTrigger: one for your bag. Hold it for more\tGrip: a whole stack");
        return lines;
    }

    /** Hytale's categories with something in them, each with its items; the ones inside others side by side. */
    private static List<Tab> categories(PlayerRef playerRef) {
        final Map<String, List<Item>> in = new HashMap<>();
        for (Item item : Item.getAssetMap().getAssetMap().values()) {
            if (item.getCategories() == null || item.isVariant()) continue;
            final ItemQuality quality = ItemQuality.getAssetMap().getAsset(item.getQualityIndex());
            if (quality != null && quality.isHiddenFromSearch()) continue;
            for (String category : item.getCategories()) in.computeIfAbsent(category, k -> new ArrayList<>()).add(item);
        }
        final List<ItemCategory> tops = new ArrayList<>(ItemCategory.getAssetMap().getAssetMap().values());
        tops.sort(Comparator.comparingInt(ItemCategory::getOrder).thenComparing(ItemCategory::getId));
        final List<Tab> tabs = new ArrayList<>();
        for (ItemCategory top : tops) {
            add(top, in.get(top.getId()), tabs, playerRef);
            if (top.getChildren() == null) continue;
            for (ItemCategory child : top.getChildren()) add(child, in.get(top.getId() + "." + child.getId()), tabs, playerRef);
        }
        return tabs;
    }

    private static void add(ItemCategory category, List<Item> items, List<Tab> tabs, PlayerRef playerRef) {
        if (items == null) return;
        items.sort(Comparator.comparing(Item::getSubCategory, Comparator.nullsLast(Comparator.naturalOrder()))
                .thenComparing(Item::getId));
        tabs.add(new Tab(ItemWords.say(category.getName(), category.getId().replace('_', ' '), playerRef), items));
    }

    private static String give(Item item, int count, Ref<EntityStore> player, Store<EntityStore> store) {
        if (!isCreative(player, store)) return "no";
        final int many = count <= 0 ? item.getMaxStack() : Math.min(count, item.getMaxStack());
        final ItemStack left = InventoryComponent.getCombined(store, player, InventoryComponent.HOTBAR_FIRST)
                .addItemStack(new ItemStack(item.getId(), many)).getRemainder();
        return !ItemStack.isEmpty(left) && left.getQuantity() >= many ? "no" : "yes";
    }
}
