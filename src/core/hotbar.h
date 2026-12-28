#pragma once

#include <cmath>

namespace hvr {

// Where things are in the piece of the HUD that hotbar_left..hotbar_bottom cut
// out, from Hytale's own layout (Hotbar.ui, Health.ui), in its 1920x1080 units:
// the off hand's slot from 507 to 585, nine slots of 78 from 609 to 1311, and
// the heart and mana icons up to 144 from the bottom, and the name of the item
// you pick from 126 to 166. Status effects end at 498.
constexpr int kOffhandSlot = 9;

// How much of that piece, from its bottom, is the hotbar alone: its slots end at
// 114, and the health bar's icon starts at 116.
constexpr float kHotbarPart = 0.671f;

// The slot at x, from 0 at the piece's left edge to 1 at its right: 0 to 8 in
// the hotbar, kOffhandSlot for the off hand's, or -1 between them.
inline int hotbar_slot(float x) {
    constexpr float kLeft = 500.0f, kRight = 1325.0f;  // the edges Settings starts with
    if (x < 0.0f || x > 1.0f) return -1;
    const float at = kLeft + x * (kRight - kLeft);
    if (at < 590.0f) return kOffhandSlot;
    if (at < 604.0f) return -1;
    const int slot = static_cast<int>(std::floor((at - 609.0f) / 78.0f));
    return slot < 0 ? 0 : slot > 8 ? 8 : slot;
}

// Whether a fingertip there touches the hotbar: across and up from its middle
// as parts of its size, and out from it in meters. It counts a little above it,
// but not below, where your hands pass each other.
inline bool on_hotbar(float across, float up, float out) {
    return std::fabs(out) < 0.04f && std::fabs(across) <= 0.5f && up >= -0.5f && up <= 0.8f;
}

// Which slot a fingertip has just touched. A finger at a slot's edge comes and
// goes, so the same slot counts again only after it was left for a while.
struct SlotTouch {
    static constexpr float kLeave = 0.35f;  // seconds
    int slot = -1;
    float away = 0;

    // at: the slot under the finger, or -1. off: touches do nothing now, and
    // a finger already there when that ends doesn't count.
    int step(int at, bool off, float dt) {
        away = at == slot ? 0 : away + dt;
        if (at < 0) {
            if (away >= kLeave) slot = -1;
            return -1;
        }
        if (at == slot) return -1;
        slot = at;
        away = 0;
        return off ? -1 : at;
    }
};

}  // namespace hvr
