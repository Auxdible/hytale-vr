// The hotbar over your hand, drawn as Hytale's own (its Hotbar.ui): the off
// hand's slot, a divider and nine slots, with a gold frame around the one that's
// out, how many there are and how worn they are. The items themselves are real
// models in front of it. Platform-free.
#pragma once

#include <algorithm>
#include <cstdio>
#include <string>

#include "ammo_label.h"
#include "hotbar.h"
#include "ui_skin.h"
#include "vrmath.h"

namespace hvr {

// How many are in each slot and how worn they are, as the server plugin tells it:
// "STACKS <count> <wear>|..." for the nine slots and then the off hand's item,
// with nothing for an empty one. wear is 0 to 99 percent left, -1 for whole.
struct Stacks {
    int count[kOffhandSlot + 1] = {};
    int wear[kOffhandSlot + 1] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
    bool operator==(const Stacks&) const = default;
};
inline bool parse_stacks(const std::string& line, Stacks& out) {
    if (line.rfind("STACKS ", 0) != 0) return false;
    Stacks stacks;
    size_t from = 7;
    for (int slot = 0; slot <= kOffhandSlot && from <= line.size(); ++slot) {
        const size_t bar = std::min(line.find('|', from), line.size());
        int count = 0, wear = -1;
        if (std::sscanf(line.substr(from, bar - from).c_str(), "%d %d", &count, &wear) == 2)
            stacks.count[slot] = std::clamp(count, 0, 9999), stacks.wear[slot] = std::clamp(wear, -1, 99);
        from = bar + 1;
    }
    out = stacks;
    return true;
}

// Hytale's own sizes: slots of 74, 4 apart. Around them is room for the gold
// frame, and over them for the name of what you take out.
struct HotbarBoard {
    static constexpr float kSlot = 74, kStep = 78, kRim = 19, kFirst = kRim + 102, kTop = 44;
    static constexpr float kWide = kFirst + 9 * kStep - 4 + kRim, kHigh = kTop + kSlot + kRim;
    static constexpr float kUnits = 825;  // of Hytale's that Settings::hotbar_width spans

    static float left(int slot) { return slot == kOffhandSlot ? kRim : kFirst + kStep * static_cast<float>(slot); }
    // A slot's middle from the board's middle, up being up.
    static Vec3 middle(int slot) { return {left(slot) + 0.5f * kSlot - 0.5f * kWide, 0.5f * kHigh - kTop - 0.5f * kSlot, 0}; }
    // The slot at x, from 0 at the board's left edge to 1 at its right, or -1.
    static int slot_at(float x) {
        const float at = x * kWide;
        if (at < 0 || at > kWide) return -1;
        if (at < kRim + kSlot + 6) return kOffhandSlot;
        if (at < kFirst - 6) return -1;
        return std::clamp(static_cast<int>((at - kFirst + 2) / kStep), 0, 8);
    }
};

// What's behind the items.
inline AmmoPicture draw_hotbar_board(bool offhand_empty) {
    using B = HotbarBoard;
    const std::string folder = "InGame/Pages/Inventory/";
    ui::Canvas canvas(B::kWide, B::kHigh, 1.5f);
    for (int slot = 0; slot <= kOffhandSlot; ++slot) {
        const float x = B::left(slot);
        if (!canvas.patch(folder + "Slot", x, B::kTop, B::kSlot, B::kSlot)) canvas.frame(x, B::kTop, B::kSlot, B::kSlot, ui::kPanel, ui::kPanelEdge, 3, 4);
    }
    if (offhand_empty) canvas.shape(folder + "UtilitySlotIcon", B::kRim + 15, B::kTop + 15, B::kSlot - 30, B::kSlot - 30, ui::kText);
    if (!canvas.patch("InGame/Hud/HotbarDivider", B::kFirst - 16, B::kTop, 4, B::kSlot))
        canvas.fill(B::kFirst - 15, B::kTop + 6, 2, B::kSlot - 12, ui::kButtonEdge);
    return canvas.label();
}

// What's in front of them.
struct HotbarFace {
    int active = -1;
    Stacks stacks;
    std::string name;                         // over the bar, for a moment
    std::string unseen[kOffhandSlot + 1];     // the names of items that have no model to show
    bool operator==(const HotbarFace&) const = default;
};
inline AmmoPicture draw_hotbar_face(const HotbarFace& face) {
    using B = HotbarBoard;
    constexpr float kCount = 25, kName = 27;
    ui::Canvas canvas(B::kWide, B::kHigh, 1.5f);
    if (face.active >= 0 && face.active < kOffhandSlot) {
        const float x = B::left(face.active);
        if (!canvas.patch("InGame/Hud/ActiveSlot", x - B::kRim, B::kTop - B::kRim, 112, 112)) {
            canvas.fill(x - 4, B::kTop - 4, B::kSlot + 8, 4, ui::kGold), canvas.fill(x - 4, B::kTop + B::kSlot, B::kSlot + 8, 4, ui::kGold);
            canvas.fill(x - 4, B::kTop, 4, B::kSlot, ui::kGold), canvas.fill(x + B::kSlot, B::kTop, 4, B::kSlot, ui::kGold);
        }
    }
    for (int slot = 0; slot <= kOffhandSlot; ++slot) {
        const float x = B::left(slot);
        if (const std::string& name = face.unseen[slot]; !name.empty()) {
            // As much of it as fits, on up to three lines.
            float y = B::kTop + 18;
            std::string rest = name;
            for (int line = 0; line < 3 && !rest.empty(); ++line, y += 17) {
                const size_t space = std::min(rest.find(' '), rest.size());
                std::string word = rest.substr(0, space);
                while (word.size() > 1 && ui::text_width(word, ui::Font::Bold, 15) > B::kSlot - 8) word.pop_back();
                canvas.text(word, x + 0.5f * (B::kSlot - ui::text_width(word, ui::Font::Bold, 15)), y, ui::Font::Bold, 15, ui::kText, 1);
                rest = space < rest.size() ? rest.substr(space + 1) : "";
            }
        }
        if (face.stacks.count[slot] > 1) {
            const std::string count = std::to_string(face.stacks.count[slot]);
            canvas.text(count, x + B::kSlot - 6 - ui::text_width(count, ui::Font::Bold, kCount), B::kTop + B::kSlot - 15, ui::Font::Bold, kCount, ui::kWhite, 2);
        }
        if (const int wear = face.stacks.wear[slot]; wear >= 0) {
            // Thicker than Hytale's, to be seen on your hand.
            canvas.fill(x + 11, B::kTop + B::kSlot - 13, 52, 6, ui::kDark);
            canvas.fill(x + 12, B::kTop + B::kSlot - 12, std::max(2.0f, 0.5f * static_cast<float>(wear)), 4,
                        wear < 20 ? ui::kBad : wear < 50 ? ui::kGold : ui::kGood);
        }
    }
    if (!face.name.empty()) {
        // Over its slot, as far as the ends of the bar let it.
        const float wide = ui::text_width(face.name, ui::Font::Bold, kName), room = B::kWide - wide - 4;
        const float middle = B::left(std::max(face.active, 0)) + 0.5f * B::kSlot;
        canvas.text(face.name, room > 4 ? std::clamp(middle - 0.5f * wide, 4.0f, room) : 4, 0.5f * (B::kTop - 8) - 2, ui::Font::Bold, kName, ui::kWhite, 2);
    }
    return canvas.label();
}

}  // namespace hvr
