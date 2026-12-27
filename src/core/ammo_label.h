// The ammo count floating by a ranged weapon: what it says, and a small
// picture of it, drawn once each time the count changes. Platform-free.
#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "held_moves.h"
#include "vrmath.h"

namespace hvr {

// "3/6" for a weapon that's loaded first (3 in it, of the 6 it holds), "24" for
// one that shoots straight from your bag. '*' is endless (Creative). Empty when
// the held item has no ammo, or the plugin doesn't say.
inline std::string ammo_text(const HeldState& held) {
    const auto number = [](int n) { return std::to_string(std::clamp(n, 0, 9999)); };
    if (held.max_loaded > 0) return number(held.loaded) + "/" + number(held.max_loaded);
    return held.endless ? "*" : held.spare >= 0 ? number(held.spare) : "";
}

// Nothing to shoot without reloading or finding more.
inline bool ammo_out(const HeldState& held) {
    return held.max_loaded > 0 ? held.loaded <= 0 : !held.endless && held.spare == 0;
}

struct AmmoPicture {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;  // premultiplied, bottom row first
};

// Blocky digits with a dark edge, so they read against snow and caves alike.
// The first number is white, or red when out; what follows is dimmer.
inline AmmoPicture draw_ammo(const std::string& text, bool out) {
    constexpr int kRows = 7, kPixel = 6;  // texture pixels per blocky one, for clean edges up close
    struct Glyph {
        char c;
        int width;
        uint8_t rows[kRows];  // top first, the leftmost column in the highest of width bits
    };
    static constexpr Glyph kGlyphs[] = {
        {'0', 5, {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}}, {'1', 5, {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E}},
        {'2', 5, {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F}}, {'3', 5, {0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E}},
        {'4', 5, {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}}, {'5', 5, {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E}},
        {'6', 5, {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}}, {'7', 5, {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}},
        {'8', 5, {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}}, {'9', 5, {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C}},
        {'A', 5, {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}}, {'D', 5, {0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E}},
        {'E', 5, {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}}, {'L', 5, {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F}},
        {'O', 5, {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}}, {'R', 5, {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11}},
        {'/', 5, {0x02, 0x02, 0x04, 0x04, 0x04, 0x08, 0x08}}, {'*', 7, {0x00, 0x36, 0x49, 0x49, 0x49, 0x36, 0x00}},
    };
    std::vector<const Glyph*> glyphs;
    int columns = 1;  // an edge all around, and a gap after each
    for (char c : text)
        for (const Glyph& g : kGlyphs)
            if (g.c == c) glyphs.push_back(&g), columns += g.width + 1;
    AmmoPicture picture;
    if (glyphs.empty()) return picture;
    const int rows = kRows + 2;
    std::vector<uint8_t> cells(static_cast<size_t>(columns * rows));  // 0 clear, 1 edge, 2 first number, 3 the rest
    int left = 1;
    uint8_t ink = 2;
    for (const Glyph* g : glyphs) {
        if (g->c == '/') ink = 3;
        for (int y = 0; y < kRows; ++y)
            for (int x = 0; x < g->width; ++x)
                if (g->rows[y] >> (g->width - 1 - x) & 1) cells[static_cast<size_t>((y + 1) * columns + left + x)] = ink;
        left += g->width + 1;
    }
    for (int y = 0; y < rows; ++y)
        for (int x = 0; x < columns; ++x) {
            uint8_t& cell = cells[static_cast<size_t>(y * columns + x)];
            for (int dy = -1; dy <= 1 && !cell; ++dy)
                for (int dx = -1; dx <= 1 && !cell; ++dx)
                    if (y + dy >= 0 && y + dy < rows && x + dx >= 0 && x + dx < columns &&
                        cells[static_cast<size_t>((y + dy) * columns + x + dx)] > 1)
                        cell = 1;
        }
    const uint8_t colors[4][4] = {{0, 0, 0, 0}, {10, 11, 14, 215}, {255, 255, 255, 255}, {176, 184, 198, 255}};
    const uint8_t red[4] = {255, 84, 60, 255};
    picture.width = columns * kPixel;
    picture.height = rows * kPixel;
    picture.rgba.resize(static_cast<size_t>(picture.width * picture.height * 4));
    for (int y = 0; y < picture.height; ++y)
        for (int x = 0; x < picture.width; ++x) {
            const uint8_t cell = cells[static_cast<size_t>((rows - 1 - y / kPixel) * columns + x / kPixel)];
            std::copy_n(cell == 2 && out ? red : colors[cell], 4,
                        &picture.rgba[static_cast<size_t>((y * picture.width + x) * 4)]);
        }
    return picture;
}

// A unit quad scaled to size at a place, upright and turned to face you. ahead
// is up when you look straight down on it.
inline Mat4 label_place(Vec3 at, Vec3 ahead, Vec3 size, Vec3 eye) {
    const Vec3 to_eye = eye - at;
    const Vec3 back = length(to_eye) > 1e-3f ? normalize(to_eye) : Vec3{0, 0, 1};
    Vec3 top{0, 1, 0};
    if (dot(top, back) > 0.98f || dot(top, back) < -0.98f) top = ahead;
    Vec3 side = cross(top, back);
    side = length(side) > 1e-3f ? normalize(side) : Vec3{1, 0, 0};
    const Vec3 columns[4] = {side, cross(back, side), back, at};
    Mat4 m;
    for (int c = 0; c < 4; ++c) m.at(0, c) = columns[c].x, m.at(1, c) = columns[c].y, m.at(2, c) = columns[c].z;
    return m * scale(size);
}

// Where the count goes: beside the grip on your body's side, turned to face
// you. Not over the weapon, so it stays out of your aim. A unit quad scaled to
// size. up is the controller's; right_hand is whether that hand holds it.
inline Mat4 ammo_place(Vec3 palm, Vec3 ahead, Vec3 up, bool right_hand, Vec3 eye, const AmmoPicture& picture) {
    ahead = normalize(ahead);
    Vec3 right = cross(ahead, up);
    right = length(right) > 1e-3f ? normalize(right) : Vec3{1, 0, 0};
    const Vec3 above = cross(right, ahead);
    const float height = 0.03f;
    const float width = height * static_cast<float>(picture.width) / static_cast<float>(std::max(picture.height, 1));
    // Its near edge stays put, so a long count grows away from the weapon.
    const float out = 0.05f + width * 0.5f;
    const Vec3 at = palm + right * (right_hand ? -out : out) + above * 0.045f + ahead * 0.05f;
    return label_place(at, ahead, {width, height, 1}, eye);
}

// Where the word on an empty crossbow goes: just over the spot your other hand
// touches to reload it, facing you.
inline Mat4 reload_place(Vec3 spot, Vec3 ahead, Vec3 eye, const AmmoPicture& picture) {
    const float height = 0.025f;
    const float width = height * static_cast<float>(picture.width) / static_cast<float>(std::max(picture.height, 1));
    return label_place(spot + Vec3{0, 0.07f, 0}, normalize(ahead), {width, height, 1}, eye);
}

}  // namespace hvr
