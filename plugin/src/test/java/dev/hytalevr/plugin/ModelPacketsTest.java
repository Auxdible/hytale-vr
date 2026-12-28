package dev.hytalevr.plugin;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertNotNull;
import static org.junit.jupiter.api.Assertions.assertNull;
import static org.junit.jupiter.api.Assertions.assertTrue;

import com.hypixel.hytale.protocol.AnimationSet;
import com.hypixel.hytale.protocol.Asset;
import com.hypixel.hytale.protocol.BlockCollisionEffect;
import com.hypixel.hytale.protocol.Model;
import com.hypixel.hytale.protocol.ModelUpdate;
import com.hypixel.hytale.protocol.PlayerSkin;
import com.hypixel.hytale.protocol.PlayerSkinUpdate;
import com.hypixel.hytale.protocol.packets.entities.EntityUpdates;
import java.lang.foreign.Arena;
import java.lang.foreign.MemorySegment;
import java.util.HashMap;
import java.util.Map;
import org.junit.jupiter.api.Test;

/** Writes our packets out and reads them back with Hytale's own code: one that fails there disconnects a player. */
class ModelPacketsTest {
    private static EntityUpdates sent(EntityUpdates packet) {
        final int size = packet.computeSize();
        try (Arena arena = Arena.ofConfined()) {
            final MemorySegment bytes = arena.allocate(size);
            assertEquals(size, packet.serialize(bytes, 0));
            return EntityUpdates.toObject(bytes);
        }
    }

    private static Model hytales(String... sets) {
        final Model model = new Model();
        model.assetId = "Boat";
        model.path = "Items/Vehicles/Boat/Boat.blockymodel";
        model.scale = 2;
        model.animationSets = new HashMap<>();
        for (String name : sets) model.animationSets.put(name, ModelPackets.loop(name, name + ".blockyanim", 0.35f));
        model.blockCollisionEffects = new BlockCollisionEffect[0];
        return model;
    }

    @Test
    void aBoatWithoutOarsCanBeSent() {
        final Model own = hytales("RowIdle", "RowForward");
        final EntityUpdates packet = sent(ModelPackets.of(7, BoatOars.withoutOars(own), ModelPackets.scale(null), null));
        assertEquals(7, packet.updates[0].networkId);
        final ModelUpdate update = (ModelUpdate) packet.updates[0].updates[0];
        final Model model = update.model;
        // Hytale's boats have no scale of their own: 0 leaves the model's.
        assertEquals(0, update.entityScale);
        assertEquals(2, model.scale);
        assertEquals("Items/Vehicles/Boat/Boat.blockymodel", model.path);
        assertEquals(own.animationSets.keySet(), model.animationSets.keySet());
        for (AnimationSet set : model.animationSets.values())
            assertEquals("HytaleVR/Boat_Without_Oars.blockyanim", set.animations[0].name);
        assertNull(model.blockCollisionEffects);
        // Hytale shares its packet with every player.
        assertEquals("RowIdle.blockyanim", own.animationSets.get("RowIdle").animations[0].name);
        assertNotNull(own.blockCollisionEffects);
    }

    @Test
    void aPlayerWithPosesCanBeSent() {
        final Map<String, AnimationSet> poses = BodyPoser.makePoses();
        final Model model = BodyPoser.withPoses(hytales("Idle"), poses);
        assertEquals(poses.size() + 1, model.animationSets.size());
        final EntityUpdates packet =
                sent(ModelPackets.of(3, model, 1, new PlayerSkinUpdate(new PlayerSkin())));
        assertEquals(2, packet.updates[0].updates.length);
        assertEquals(model.animationSets.keySet(), ((ModelUpdate) packet.updates[0].updates[0]).model.animationSets.keySet());
    }

    @Test
    void ourFilesCanBeAnnouncedToWhoeverJoins() throws Exception {
        for (BodyPoser.Made file : BodyPoser.makeFiles()) announced(file);
        announced(BoatOars.file());
    }

    private static void announced(BodyPoser.Made file) throws Exception {
        final Asset asset = file.toPacket();
        try (Arena arena = Arena.ofConfined()) {
            final MemorySegment bytes = arena.allocate(asset.computeSize());
            assertEquals(asset.computeSize(), asset.serialize(bytes, 0));
            assertEquals(asset, Asset.toObject(bytes, 0));
        }
        assertTrue(file.getBlob().get().length > 0);
        assertEquals(4, file.readBlobPrefix(4).byteSize());
    }
}
