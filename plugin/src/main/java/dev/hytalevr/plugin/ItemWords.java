package dev.hytalevr.plugin;

import com.hypixel.hytale.server.core.asset.type.item.config.Item;
import com.hypixel.hytale.server.core.asset.type.item.config.ItemArmor;
import com.hypixel.hytale.server.core.asset.type.item.config.ItemQuality;
import com.hypixel.hytale.server.core.modules.entity.damage.DamageCause;
import com.hypixel.hytale.server.core.modules.entity.damage.ResistanceModifier;
import com.hypixel.hytale.server.core.modules.entitystats.asset.EntityStatType;
import com.hypixel.hytale.server.core.modules.entitystats.modifier.StaticModifier;
import com.hypixel.hytale.server.core.universe.PlayerRef;
import java.util.ArrayList;
import java.util.List;
import java.util.Map;

/** What there is to read about an item, as in the box Hytale shows over it in its inventory. */
final class ItemWords {
    private ItemWords() {}

    /** Its quality, what armor does and its description, in the player's language, apart by tabs. */
    static String about(Item item, PlayerRef playerRef) {
        final List<String> lines = new ArrayList<>();
        final ItemQuality quality = ItemQuality.getAssetMap().getAsset(item.getQualityIndex());
        if (quality != null && quality.isVisibleQualityLabel())
            lines.add(say(quality.getLocalizationKey(), quality.getId(), playerRef));
        if (item.getArmor() != null) armor(item.getArmor(), lines);
        lines.add(say(item.getDescriptionTranslationKey(), "", playerRef));
        lines.removeIf(String::isEmpty);
        return String.join("\t", lines);
    }

    /** A text of Hytale's in the player's language, or the other when there's none the letters can write. */
    static String say(String key, String otherwise, PlayerRef playerRef) {
        final String said = key == null ? "" : PackMessage.plainText(AnvilCraft.words(key, "", playerRef));
        return said.isEmpty() ? PackMessage.plainText(otherwise) : said;
    }

    private static void armor(ItemArmor armor, List<String> lines) {
        if (armor.getStatModifiers() != null)
            for (var entry : armor.getStatModifiers().int2ObjectEntrySet()) {
                final EntityStatType stat = EntityStatType.getAssetMap().getAsset(entry.getIntKey());
                if (stat == null || entry.getValue() == null) continue;
                for (StaticModifier modifier : entry.getValue()) {
                    final boolean adds = modifier.getCalculationType() == StaticModifier.CalculationType.ADDITIVE;
                    lines.add(PackMessage.amount(stat.getId(), adds ? modifier.getAmount() : (modifier.getAmount() - 1) * 100, !adds));
                }
            }
        if (armor.getDamageResistanceValues() != null)
            for (Map.Entry<DamageCause, ResistanceModifier[]> entry : armor.getDamageResistanceValues().entrySet())
                for (ResistanceModifier modifier : entry.getValue()) {
                    final boolean percent =
                            modifier.getCalculationType() == ResistanceModifier.ResistanceCalculationType.PERCENT;
                    lines.add(PackMessage.amount(entry.getKey().getId() + " resistance",
                            percent ? modifier.getAmount() * 100 : modifier.getAmount(), percent));
                }
        lines.removeIf(String::isEmpty);
    }
}
