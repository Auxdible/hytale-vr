package dev.hytalevr.plugin;

import com.hypixel.hytale.component.ArchetypeChunk;
import com.hypixel.hytale.component.CommandBuffer;
import com.hypixel.hytale.component.Ref;
import com.hypixel.hytale.component.Store;
import com.hypixel.hytale.component.query.Query;
import com.hypixel.hytale.component.system.EntityEventSystem;
import com.hypixel.hytale.protocol.Packet;
import com.hypixel.hytale.protocol.packets.interface_.Page;
import com.hypixel.hytale.protocol.packets.interface_.SetPage;
import com.hypixel.hytale.protocol.packets.window.CloseWindow;
import com.hypixel.hytale.protocol.packets.window.OpenWindow;
import com.hypixel.hytale.protocol.packets.window.UpdateWindow;
import com.hypixel.hytale.protocol.packets.window.WindowType;
import com.hypixel.hytale.server.core.entity.entities.Player;
import com.hypixel.hytale.server.core.entity.entities.player.windows.WindowManager;
import com.hypixel.hytale.server.core.event.events.ecs.UseBlockEvent;
import com.hypixel.hytale.server.core.modules.block.BlockModule;
import com.hypixel.hytale.server.core.modules.block.components.ItemContainerBlock;
import com.hypixel.hytale.server.core.universe.PlayerRef;
import com.hypixel.hytale.server.core.universe.world.storage.EntityStore;
import java.util.function.Consumer;
import java.util.function.Function;
import org.joml.Vector3i;

/** Chests a VR player goes through by hand, beside their backpack: see {@link ChestWatch}. */
final class HandChest {
    private HandChest() {}

    /** Whether a packet stays away from the player's game. Tells the mod as a chest opens and shuts. */
    static boolean keeps(VrPlayer vr, Packet packet) {
        final ChestWatch chest = vr.chest;
        final long now = System.nanoTime();
        if (packet instanceof SetPage page) return page.page == Page.Bench && chest.keepsPage(now);
        if (packet instanceof OpenWindow opened) {
            if (opened.windowType != WindowType.Container || !chest.keepsOpened(opened.id, now)) return false;
            vr.tell("PACK chest 1");
            return true;
        }
        if (packet instanceof UpdateWindow changed) return chest.keepsChange(changed.id);
        if (packet instanceof CloseWindow closed) {
            if (!chest.keepsClosed(closed.id)) return false;
            if (chest.open() == ChestWatch.NONE) vr.tell("PACK chest 0");
            return true;
        }
        return false;
    }

    /** Must run on the player's world thread. Shuts every chest they have open by hand. */
    static void shut(ChestWatch chest, Ref<EntityStore> player, Store<EntityStore> store) {
        final Player self = store.getComponent(player, Player.getComponentType());
        if (self == null) return;
        final WindowManager windows = self.getWindowManager();
        for (int window : chest.all()) {
            if (windows.getWindow(window) != null) windows.closeWindow(player, window, store);
            else chest.keepsClosed(window);
        }
    }

    /** Notices a VR player using a chest, before Hytale opens it. */
    static final class Used extends EntityEventSystem<EntityStore, UseBlockEvent.Pre> {
        private final Function<PlayerRef, VrPlayer> players;
        private final Consumer<Throwable> onFailure;
        private boolean failed;

        Used(Function<PlayerRef, VrPlayer> players, Consumer<Throwable> onFailure) {
            super(UseBlockEvent.Pre.class);
            this.players = players;
            this.onFailure = onFailure;
        }

        @Override
        public Query<EntityStore> getQuery() {
            return PlayerRef.getComponentType();
        }

        @Override
        public void handle(int index, ArchetypeChunk<EntityStore> chunk, Store<EntityStore> store,
                           CommandBuffer<EntityStore> commands, UseBlockEvent.Pre event) {
            if (failed || event.isCancelled()) return;
            try {
                final PlayerRef player = chunk.getComponent(index, PlayerRef.getComponentType());
                final VrPlayer vr = player != null ? players.apply(player) : null;
                if (vr == null) return;
                final Vector3i at = event.getTargetBlock();
                if (BlockModule.getComponent(ItemContainerBlock.getComponentType(), store.getExternalData().getWorld(),
                        at.x, at.y, at.z) != null) vr.chest.used(System.nanoTime());
            } catch (RuntimeException | LinkageError e) {
                failed = true;
                onFailure.accept(e);
            }
        }
    }
}
