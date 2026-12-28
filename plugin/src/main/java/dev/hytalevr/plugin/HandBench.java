package dev.hytalevr.plugin;

import com.hypixel.hytale.builtin.crafting.CraftingPlugin;
import com.hypixel.hytale.builtin.crafting.component.BenchBlock;
import com.hypixel.hytale.component.Store;
import com.hypixel.hytale.protocol.BenchType;
import com.hypixel.hytale.protocol.BlockParticleEvent;
import com.hypixel.hytale.protocol.BlockSoundEvent;
import com.hypixel.hytale.protocol.SoundCategory;
import com.hypixel.hytale.server.core.asset.type.blockparticle.config.BlockParticleSet;
import com.hypixel.hytale.server.core.asset.type.blocksound.config.BlockSoundSet;
import com.hypixel.hytale.server.core.asset.type.blocktype.config.BlockType;
import com.hypixel.hytale.server.core.asset.type.blocktype.config.RotationTuple;
import com.hypixel.hytale.server.core.asset.type.blocktype.config.bench.Bench;
import com.hypixel.hytale.server.core.asset.type.item.config.Item;
import com.hypixel.hytale.server.core.asset.type.particle.config.ParticleSystem;
import com.hypixel.hytale.server.core.asset.type.soundevent.config.SoundEvent;
import com.hypixel.hytale.server.core.modules.block.BlockModule;
import com.hypixel.hytale.server.core.universe.world.ParticleUtil;
import com.hypixel.hytale.server.core.universe.world.SoundUtil;
import com.hypixel.hytale.server.core.universe.world.World;
import com.hypixel.hytale.server.core.universe.world.storage.EntityStore;
import org.joml.Vector3d;

/** A bench a player can work at by hand: where it is, and how its work is done. */
record HandBench(BlockType type, int turn, int x, int y, int z, AnvilMath.Spot spot, Way way) {
    /** The work itself, as the client knows it, and what its hands hold for it. */
    enum Motion {
        HAMMER("hammer", "Tool_Hammer_Iron"), CHOP("chop", "Weapon_Daggers_Iron"), SHAKE("shake", "Potion_Empty"),
        STIR("stir", "Ingredient_Stick"), WAVE("stir", "Weapon_Wand_Wood"), LOAD("load", null);

        final String word, tool;

        Motion(String word, String tool) {
            this.word = word;
            this.tool = tool;
        }
    }

    /** verb: what a sign at it says a grip does. things: what it makes. metal: it rings and sparks. */
    record Way(Motion motion, String verb, String things, boolean metal) {}

    private static final String ANVIL = "Weapon_Bench";
    private static final String CLANG = "SFX_Metal_Hit";
    private static final String SPARKS = "Block_Hit_Metal";
    /** How far a bench may be from the eye, in blocks. */
    private static final double REACH = 6;

    boolean same(HandBench other) {
        return other != null && x == other.x && y == other.y && z == other.z && bench().getId().equals(other.bench().getId());
    }

    Bench bench() {
        return type.getBench();
    }

    double[] at() {
        return spot.at();
    }

    boolean loads() {
        return way.motion == Motion.LOAD;
    }

    /** How many quarter turns the bench has. */
    int quarters() {
        return RotationTuple.get(turn).yaw().ordinal();
    }

    int tier(World world) {
        final BenchBlock block = BlockModule.getComponent(BenchBlock.getComponentType(), world, x, y, z);
        return block != null ? block.getTierLevel() : 1;
    }

    /** How this bench is worked, or null for one that keeps its own screen: those without recipes, and other blocks. */
    static Way wayOf(BlockType type) {
        final Bench bench = type != null ? type.getBench() : null;
        if (bench == null || bench.getId() == null) return null;
        final BenchType kind = bench.getType();
        if (kind != BenchType.Crafting && kind != BenchType.Processing && kind != BenchType.StructuralCrafting) return null;
        if (type.getItem() == null || CraftingPlugin.getBenchRecipes(bench).isEmpty()) return null;
        if (kind == BenchType.Processing) return new Way(Motion.LOAD, "USE", "THINGS", false);
        if (ANVIL.equals(bench.getId())) return new Way(Motion.HAMMER, "FORGE", "WEAPONS", true);
        final String item = type.getItem().getId();
        if (item.contains("Bench_Armour")) return new Way(Motion.HAMMER, "FORGE", "ARMOR", true);
        if (item.contains("Bench_Cooking")) return new Way(Motion.CHOP, "COOK", "DISHES", false);
        if (item.contains("Bench_Alchemy")) return new Way(Motion.SHAKE, "BREW", "BREWS", false);
        if (item.contains("Bench_Arcane")) return new Way(Motion.WAVE, "ENCHANT", "THINGS", false);
        if (item.contains("Bench_Farming")) return new Way(Motion.STIR, "MIX", "THINGS", false);
        if (item.contains("Bench_Furniture")) return new Way(Motion.HAMMER, "BUILD", "FURNITURE", false);
        return new Way(Motion.HAMMER, kind == BenchType.StructuralCrafting ? "SHAPE BLOCKS" : "CRAFT", "THINGS", false);
    }

    /**
     * The bench you look at, of those within reach. The one being worked at stays
     * the one, unless you've gone over to another and look at that; busy: not even then.
     */
    static HandBench find(World world, double[] eye, double[] way, HandBench kept, boolean busy) {
        final HandBench[] best = new HandBench[2];
        final double[] least = {Double.MAX_VALUE};
        HeadCheck.blocks(world.getChunkStore(), eye, eye, REACH, (type, turn, x, y, z) -> {
            if (type.getBench() == null) return;
            final Way how = wayOf(type);
            if (how == null) return;
            final int quarters = RotationTuple.get(turn).yaw().ordinal();
            final AnvilMath.Spot spot = ANVIL.equals(type.getBench().getId()) ? AnvilMath.anvil(x, y, z, quarters)
                    : AnvilMath.spot(HeadCheck.boxesOf(type.getHitboxTypeIndex(), turn, x, y, z), y, quarters);
            if (spot == null || away(eye, spot.at()) >= REACH) return;
            final HandBench found = new HandBench(type, turn, x, y, z, spot, how);
            if (kept != null && kept.same(found)) best[1] = found;
            final double off = way == null ? away(eye, spot.at())
                    : AnvilMath.aside(eye, way, spot.at()) + 0.3 * away(eye, spot.at());
            if (off >= least[0]) return;
            best[0] = found;
            least[0] = off;
        });
        if (best[1] == null || best[1].same(best[0])) return best[0];
        return busy || away(eye, best[1].at()) < away(eye, best[0].at()) + 1 ? best[1] : best[0];
    }

    private static double away(double[] eye, double[] at) {
        return Math.sqrt(Math.pow(at[0] - eye[0], 2) + Math.pow(at[1] - eye[1], 2) + Math.pow(at[2] - eye[2], 2));
    }

    /** What a blow sounds and looks like: metal's, or the bench's own as if it were hit. */
    void struck(Store<EntityStore> store) {
        int sound = 0;
        String dust = null;
        if (way.metal) {
            sound = SoundEvent.getAssetMap().getIndexOrDefault(CLANG, 0);
            dust = SPARKS;
        } else {
            final BlockSoundSet sounds = BlockSoundSet.getAssetMap().getAsset(type.getBlockSoundSetIndex());
            if (sounds != null) sound = sounds.getSoundEventIndices().getOrDefault(BlockSoundEvent.Hit, 0);
            final BlockParticleSet particles = type.getBlockParticleSetId() == null ? null
                    : BlockParticleSet.getAssetMap().getAsset(type.getBlockParticleSetId());
            if (particles != null) dust = particles.getParticleSystemIds().get(BlockParticleEvent.Hit);
        }
        sound(sound, store);
        if (dust != null && ParticleSystem.getAssetMap().getAsset(dust) != null)
            ParticleUtil.spawnParticleEffect(dust, new Vector3d(at()[0], at()[1] + 0.1, at()[2]), store);
    }

    void sound(int index, Store<EntityStore> store) {
        if (index > 0) SoundUtil.playSoundEvent3d(index, SoundCategory.SFX, at()[0], at()[1], at()[2], store);
    }

    /** What your hand holds for the work: the bench's own kind of tool, or the hammer where there's no such item. */
    Item tool(Motion motion) {
        final Item own = motion.tool != null ? Item.getAssetMap().getAsset(motion.tool) : null;
        return own != null ? own : Item.getAssetMap().getAsset(Motion.HAMMER.tool);
    }
}
