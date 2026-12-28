package dev.hytalevr.plugin;

import com.hypixel.hytale.component.ArchetypeChunk;
import com.hypixel.hytale.component.CommandBuffer;
import com.hypixel.hytale.component.Store;
import com.hypixel.hytale.component.query.Query;
import com.hypixel.hytale.component.system.EntityEventSystem;
import com.hypixel.hytale.server.core.event.events.ecs.UseBlockEvent;
import com.hypixel.hytale.server.core.universe.PlayerRef;
import com.hypixel.hytale.server.core.universe.world.storage.EntityStore;
import java.util.function.Consumer;

/** Keeps the anvil's own menu shut for a player who crafts at it by hand, whichever button would open it. */
final class AnvilMenu extends EntityEventSystem<EntityStore, UseBlockEvent.Pre> {
    private final Consumer<Throwable> onFailure;
    private boolean failed;

    AnvilMenu(Consumer<Throwable> onFailure) {
        super(UseBlockEvent.Pre.class);
        this.onFailure = onFailure;
    }

    @Override
    public Query<EntityStore> getQuery() {
        return PlayerRef.getComponentType();
    }

    @Override
    public void handle(int index, ArchetypeChunk<EntityStore> chunk, Store<EntityStore> store,
                       CommandBuffer<EntityStore> commands, UseBlockEvent.Pre event) {
        if (failed) return;
        try {
            final PlayerRef player = chunk.getComponent(index, PlayerRef.getComponentType());
            if (player != null && AnvilCraft.byHand(player.getUuid(), event.getBlockType())) event.setCancelled(true);
        } catch (RuntimeException | LinkageError e) {
            failed = true;
            onFailure.accept(e);
        }
    }
}
