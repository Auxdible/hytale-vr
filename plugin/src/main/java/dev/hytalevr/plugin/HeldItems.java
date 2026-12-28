package dev.hytalevr.plugin;

import com.google.gson.JsonElement;
import com.google.gson.JsonParser;
import com.hypixel.hytale.component.Ref;
import com.hypixel.hytale.component.Store;
import com.hypixel.hytale.logger.HytaleLogger;
import com.hypixel.hytale.protocol.BlockTextures;
import com.hypixel.hytale.protocol.DrawType;
import com.hypixel.hytale.protocol.ItemAnimation;
import com.hypixel.hytale.protocol.ItemAppearanceCondition;
import com.hypixel.hytale.protocol.ItemBase;
import com.hypixel.hytale.protocol.ValueType;
import com.hypixel.hytale.server.core.asset.common.CommonAsset;
import com.hypixel.hytale.server.core.asset.common.CommonAssetRegistry;
import com.hypixel.hytale.server.core.asset.type.blocktype.config.BlockType;
import com.hypixel.hytale.server.core.asset.type.item.config.Item;
import com.hypixel.hytale.server.core.asset.type.itemanimation.config.ItemPlayerAnimations;
import com.hypixel.hytale.server.core.entity.movement.MovementStatesComponent;
import com.hypixel.hytale.server.core.inventory.InventoryComponent;
import com.hypixel.hytale.server.core.inventory.ItemStack;
import com.hypixel.hytale.server.core.modules.entitystats.EntityStatMap;
import com.hypixel.hytale.server.core.modules.entitystats.EntityStatValue;
import com.hypixel.hytale.server.core.modules.entitystats.asset.EntityStatType;
import com.hypixel.hytale.server.core.universe.PlayerRef;
import com.hypixel.hytale.server.core.universe.world.World;
import com.hypixel.hytale.server.core.universe.world.storage.EntityStore;
import java.io.IOException;
import java.lang.foreign.MemorySegment;
import java.lang.foreign.ValueLayout;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.TreeMap;
import java.util.concurrent.ConcurrentHashMap;
import java.util.logging.Level;

/**
 * Tells the VR mod which item is in each hand and which files draw it, so it
 * can show the real model in the hand, a mod's items included.
 */
final class HeldItems {
    private static final HytaleLogger LOGGER = HytaleLogger.forEnclosingClass();
    static final int MAIN = 0;
    static final int OFF_HAND = 1;
    private static final String EMPTY = "{}";
    /** How often a described item's files are checked for having been reloaded, in nanoseconds. */
    private static final long RECHECK = 1_000_000_000L;

    /** Described items by id. An item reloaded from its files is a new object, which replaces its entry. */
    private static final Map<String, Described> CACHE = new ConcurrentHashMap<>();

    private HeldItems() {}

    /**
     * Sends ITEM lines for the hands whose item changed, and OFFHAND and HOTBAR
     * lines when those slots did, since this client was last told. Must run on
     * the player's world thread.
     */
    static void send(BridgeServer.Client client, PlayerRef playerRef, World world) {
        final Ref<EntityStore> player = playerRef.getReference();
        if (player == null || !player.isValid()) return;
        final Store<EntityStore> store = world.getEntityStore().getStore();
        final InventoryComponent.Utility utility =
                store.getComponent(player, InventoryComponent.Utility.getComponentType());
        sendSlot(client, MAIN, SwingHandler.heldItem(player, store), player, store);
        final String slots = OffHand.describe(playerRef, player, store);
        if (slots != null && !slots.equals(client.sentOffHand) && client.send(slots)) client.sentOffHand = slots;
        final String hotbar = OffHand.describeHotbar(playerRef, player, store);
        if (hotbar != null && !hotbar.equals(client.sentHotbar) && client.send(hotbar)) client.sentHotbar = hotbar;
        final String stacks = OffHand.describeStacks(player, store);
        if (stacks != null && !stacks.equals(client.sentStacks) && client.send(stacks)) client.sentStacks = stacks;
        sendCarried(client, player, store, utility != null ? utility.getActiveItem() : null);
        sendSlot(client, OFF_HAND, utility != null ? utility.getActiveItem() : null, player, store);
    }

    /** CARRY lines for the items in the hotbar and the off hand that changed, which the mod draws on the player's body and in its own hotbar. */
    private static void sendCarried(BridgeServer.Client client, Ref<EntityStore> player, Store<EntityStore> store,
                                    ItemStack offHand) {
        final InventoryComponent.Hotbar hotbar =
                store.getComponent(player, InventoryComponent.Hotbar.getComponentType());
        if (hotbar == null) return;
        final int count = Math.min(hotbar.getInventory().getCapacity(), OffHand.HOTBAR_SLOTS);
        for (short slot = 0; slot <= OffHand.HOTBAR_SLOTS; slot++) {
            final ItemStack stack = slot < count ? hotbar.getInventory().getItemStack(slot)
                    : slot == OffHand.HOTBAR_SLOTS ? offHand : null;
            final Item item = ItemStack.isEmpty(stack) ? null : stack.getItem();
            final String json = item == null ? EMPTY : describeLoose(item);
            if (json.equals(client.sentCarried.get(slot))) continue;
            if (client.send("CARRY " + slot + " " + json)) client.sentCarried.set(slot, json);
        }
    }

    private static void sendSlot(BridgeServer.Client client, int slot, ItemStack stack, Ref<EntityStore> player,
                                 Store<EntityStore> store) {
        final Item item = ItemStack.isEmpty(stack) ? null : stack.getItem();
        final String json = item == null ? EMPTY : describe(stack, item, player, store);
        if (json.equals(client.sentItems.get(slot))) return;
        if (client.send("ITEM " + slot + " " + json)) client.sentItems.set(slot, json);
    }

    private static String describe(ItemStack stack, Item item, Ref<EntityStore> player, Store<EntityStore> store) {
        final BlockType block = blockOf(item);
        final ItemPlayerAnimations animations = animationsOf(item);
        Described described = CACHE.get(item.getId());
        if (described == null || described.item != item || described.block != block
                || described.animations != animations) {
            described = new Described(item, block, animations, SwingHandler.heldKind(stack));
            CACHE.put(item.getId(), described);
        }
        ItemRules.Look look = null;
        if (!described.looks.isEmpty()) {
            final EntityStatMap stats = store.getComponent(player, EntityStatMap.getComponentType());
            final MovementStatesComponent movement =
                    store.getComponent(player, MovementStatesComponent.getComponentType());
            look = ItemRules.pick(described.looks, wanted -> statValue(wanted, stats, movement));
        }
        return described.json(look);
    }

    /** Items that lie about rather than being held, by id: without how a player moves with them. */
    private static final Map<String, Described> LOOSE = new ConcurrentHashMap<>();

    /** The JSON for an item that isn't in a hand. Must run on a world thread. */
    static String describeLoose(Item item) {
        final BlockType block = blockOf(item);
        Described described = LOOSE.get(item.getId());
        if (described == null || described.item != item || described.block != block) {
            described = new Described(item, block, null, SwingHandler.heldKind(new ItemStack(item.getId())));
            LOOSE.put(item.getId(), described);
        }
        return described.json(null);
    }

    /** A picture of Hytale's, described like a block with it on every side; "" when the server doesn't have the file. */
    static String describePicture(String path) {
        final CommonAsset file = path != null && ItemRules.isServedPath(path) ? CommonAssetRegistry.getByName(path) : null;
        if (file == null) return "";
        final HeldItemInfo info = new HeldItemInfo();
        info.id = "Picture";
        info.kind = "block";
        info.cube = new String[] {path, path, path, path, path, path};
        return info.toJson(asked -> file.getHash());
    }

    private static float statValue(ItemRules.Look look, EntityStatMap stats, MovementStatesComponent movement) {
        // GlidingActive follows the player's gliding by regenerating 1 up or
        // down every 0.1 s: the movement itself says so at once.
        if (look.gliding() && movement != null && movement.getMovementStates() != null)
            return movement.getMovementStates().gliding ? look.percent() ? 100 : 1 : 0;
        final EntityStatValue stat = stats != null && look.stat() >= 0 ? stats.get(look.stat()) : null;
        if (stat == null) return Float.NaN;
        return look.percent() ? stat.asPercentage() * 100 : stat.get();
    }

    private static BlockType blockOf(Item item) {
        return item.hasBlockType() && item.getBlockId() != null
                ? BlockType.getAssetMap().getAsset(item.getBlockId()) : null;
    }

    private static ItemPlayerAnimations animationsOf(Item item) {
        final String set = item.getPlayerAnimationsId();
        return set != null ? ItemPlayerAnimations.getAssetMap().getAsset(set) : null;
    }

    /** One item as last loaded, with the JSON for each look it has been seen in. */
    private static final class Described {
        final Item item;
        final BlockType block;
        final ItemPlayerAnimations animations;
        final String kind;
        /** Only the looks that change the model or texture: others just add particles or sounds. */
        final List<ItemRules.Look> looks;
        /** By look; the item's own look is under OWN, since a map like this can't have null keys. */
        private final Map<Object, Written> written = new ConcurrentHashMap<>();
        private static final Object OWN = new Object();

        Described(Item item, BlockType block, ItemPlayerAnimations animations, String kind) {
            this.item = item;
            this.block = block;
            this.animations = animations;
            this.kind = kind;
            this.looks = looksOf(item, kind);
        }

        String json(ItemRules.Look look) {
            final Object key = look != null ? look : OWN;
            Written json = written.get(key);
            if (json == null || json.isStale()) {
                json = write(look);
                written.put(key, json);
            }
            return json.json;
        }

        private Written write(ItemRules.Look look) {
            // The files as they are now; null for one the server doesn't have (yet).
            final Map<String, CommonAsset> files = new HashMap<>();
            try {
                final HeldItemInfo info = infoOf(look);
                final String vrFile = ItemRules.vrFile(info.model);
                if (vrFile != null) {
                    final CommonAsset file = CommonAssetRegistry.getByName(vrFile);
                    files.put(vrFile, file);
                    info.vr = vrSettings(file);
                }
                for (String path : info.paths()) files.put(path, CommonAssetRegistry.getByName(path));
                return new Written(info.toJson(path -> {
                    final CommonAsset file = files.get(path);
                    return file != null ? file.getHash() : null;
                }), files);
            } catch (RuntimeException | LinkageError e) {
                // Not sending anything would leave the last item in the hand:
                // say what it is, without a model. Kept, so this logs once per load.
                LOGGER.at(Level.WARNING).withCause(e).log("VR can't describe the item " + item.getId());
                final HeldItemInfo bare = new HeldItemInfo();
                bare.id = item.getId();
                bare.kind = kind;
                return new Written(bare.toJson(path -> null), files);
            }
        }

        private HeldItemInfo infoOf(ItemRules.Look look) {
            // What Hytale sends its own client, which also has the fields Item keeps to itself.
            final ItemBase base = item.toPacket();
            final com.hypixel.hytale.protocol.BlockType shape = block != null ? block.toPacket() : null;
            final HeldItemInfo info = new HeldItemInfo();
            info.id = item.getId();
            info.kind = kind;
            info.model = base.model;
            info.texture = base.texture;
            info.scale = base.scale;
            info.animation = base.animation;
            info.set = item.getPlayerAnimationsId();
            info.dual = base.weapon != null && base.weapon.renderDualWielded;
            // An item's own model stands in for its block's.
            if (info.model == null && shape != null) fromBlock(info, shape);
            if (look != null) {
                if (look.model() != null) info.model = look.model();
                if (look.texture() != null) info.texture = look.texture();
            }
            if (animations != null && animations.getAnimations() != null) {
                for (Map.Entry<String, ItemAnimation> entry : animations.getAnimations().entrySet()) {
                    final ItemAnimation anim = entry.getValue();
                    if (anim == null || !ItemRules.isSentAnimation(entry.getKey())) continue;
                    if (anim.firstPerson == null && anim.thirdPerson == null) continue;
                    info.anims.put(entry.getKey(), new HeldItemInfo.Anim(anim.firstPerson, anim.thirdPerson,
                            anim.speed, anim.looping));
                }
            }
            return info;
        }

        private static void fromBlock(HeldItemInfo info, com.hypixel.hytale.protocol.BlockType shape) {
            final boolean cube = shape.drawType == DrawType.Cube || shape.drawType == DrawType.CubeWithModel;
            if (cube && shape.cubeTextures != null && shape.cubeTextures.length > 0) {
                // The first of the block's random variants. Front is south (+z), left is west (-x).
                final BlockTextures faces = shape.cubeTextures[0];
                info.cube = new String[] {faces.front, faces.back, faces.left, faces.right, faces.top, faces.bottom};
            }
            if (shape.model != null && shape.drawType != DrawType.Cube) {
                info.model = shape.model;
                info.scale *= shape.modelScale;
                if (shape.modelTexture != null && shape.modelTexture.length > 0)
                    info.texture = shape.modelTexture[0].texture;
                if (info.animation == null) info.animation = shape.modelAnimation;
            }
            if (shape.tint != null)
                info.tint = ItemRules.tint(shape.tint.top, shape.biomeTint != null ? shape.biomeTint.top : 0);
        }
    }

    /** A described look's JSON and the files it was made from. */
    private static final class Written {
        final String json;
        private final Map<String, CommonAsset> files;
        private volatile long checked = System.nanoTime();

        Written(String json, Map<String, CommonAsset> files) {
            this.json = json;
            this.files = files;
        }

        /** Whether a file was reloaded, added or removed since; looked at once a second at most. */
        boolean isStale() {
            final long now = System.nanoTime();
            if (now - checked < RECHECK) return false;
            checked = now;
            for (Map.Entry<String, CommonAsset> file : files.entrySet())
                if (CommonAssetRegistry.getByName(file.getKey()) != file.getValue()) return true;
            return false;
        }
    }

    private static List<ItemRules.Look> looksOf(Item item, String kind) {
        final List<ItemRules.Look> looks = new ArrayList<>();
        try {
            final Map<Integer, ItemAppearanceCondition[]> byStat = item.toPacket().itemAppearanceConditions;
            if (byStat == null) return looks;
            final int gliding = EntityStatType.getAssetMap().getIndex("GlidingActive");
            // In the stats' order, so the same one wins every time.
            for (Map.Entry<Integer, ItemAppearanceCondition[]> entry : new TreeMap<>(byStat).entrySet()) {
                final int stat = entry.getKey();
                // A stat Hytale doesn't know has a negative index: on a glider that's taken for gliding.
                final boolean isGliding = stat == gliding && (gliding >= 0 || kind.equals("glider"));
                for (ItemAppearanceCondition condition : entry.getValue()) {
                    if (condition == null || condition.condition == null) continue;
                    if (condition.model == null && condition.texture == null) continue;
                    looks.add(new ItemRules.Look(stat, isGliding, condition.conditionValueType == ValueType.Percent,
                            condition.condition.inclusiveMin, condition.condition.inclusiveMax,
                            condition.model, condition.texture));
                }
            }
        } catch (RuntimeException | LinkageError e) {
            looks.clear();  // The item's own look will do.
        }
        return looks;
    }

    /** A mod author's VR settings on one line, or null when there are none or they can't be used. */
    private static String vrSettings(CommonAsset file) {
        if (file == null) return null;
        try {
            // Read here on the world thread: it's tiny and only read when the item is first described.
            final byte[] bytes = read(file, ItemRules.MAX_VR_FILE);
            if (bytes == null) return null;
            final JsonElement json = JsonParser.parseString(new String(bytes, StandardCharsets.UTF_8));
            return json.isJsonObject() ? json.toString() : null;
        } catch (IOException | RuntimeException e) {
            return null;
        }
    }

    /** A file's bytes, or null when there are more than max. Reads the disk (or pack) on this thread. */
    private static byte[] read(CommonAsset file, int max) throws IOException {
        final MemorySegment start = file.getBlobPrefix(max + 1);
        return start.byteSize() > max ? null : start.toArray(ValueLayout.JAVA_BYTE);
    }

    /** Answers FILE: the file's lines, or that there's no such file. Not for the world thread. */
    static void sendFile(BridgeServer.Client client, String path) {
        byte[] bytes = null;
        try {
            final CommonAsset file = ItemRules.isServedPath(path) ? CommonAssetRegistry.getByName(path) : null;
            if (file != null) bytes = read(file, ItemRules.MAX_FILE);
        } catch (IOException | RuntimeException | LinkageError e) {
            // Unreadable is as good as not there.
        }
        if (bytes == null) client.send(ItemRules.noFile(path));
        else ItemRules.fileLines(path, bytes, client::send);
    }
}
