#pragma once

#include <cmath>

namespace hvr {

// Where things are in the piece of the HUD that hotbar_left..hotbar_bottom cut
// out, from Hytale's own layout (Hotbar.ui, Health.ui), in its 1920x1080 units:
// the off hand's slot from 507 to 585, nine slots of 78 from 609 to 1311, and
// the heart and mana icons up to 144 from the bottom. Status effects end at 498.
constexpr int kOffhandSlot = 9;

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

}  // namespace hvr
