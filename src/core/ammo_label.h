// The ammo count floating by a ranged weapon: what it says, and a small
// picture of it, drawn once each time the count changes. Platform-free.
#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "ui_skin.h"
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

// How much higher a label's picture is than the plain size asked for, so its
// letters come out that size with room for the edge and for tails below the line.
constexpr float kLabelRoom = 1.25f;

// Words that float by themselves, white with a dark edge, so they read against
// snow and caves alike. The first number is white, or red when out; what
// follows a slash is dimmer. A star is endless.
inline AmmoPicture draw_ammo(const std::string& text, bool out) {
    constexpr float kHigh = 34, kSize = 28, kEdge = 2.5f, kScale = 2;
    const bool font = !ui::skin().fonts[static_cast<int>(ui::Font::Bold)].empty();
    const size_t slash = text.find('/');
    const auto shown = [&](const std::string& s) { return s == "*" && font ? std::string("\xE2\x88\x9E") : s; };
    const std::string first = shown(text.substr(0, slash)), rest = slash == std::string::npos ? "" : text.substr(slash);
    const float wide = ui::text_width(first, ui::Font::Bold, kSize), more = ui::text_width(rest, ui::Font::Bold, kSize);
    if (wide + more <= 0) return {};
    const float gap = rest.empty() ? 0.0f : 2.0f;
    ui::Canvas canvas(wide + gap + more + 2 * kEdge + 2, kHigh, kScale);
    if (!rest.empty()) canvas.text(rest, kEdge + 1 + wide + gap, 0.47f * kHigh, ui::Font::Bold, kSize, ui::kDimText, kEdge);
    canvas.text(first, kEdge + 1, 0.47f * kHigh, ui::Font::Bold, kSize, out ? ui::Color{255, 84, 60} : ui::kWhite, kEdge);
    return canvas.label();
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
    const float height = 0.03f * kLabelRoom;
    const float width = height * static_cast<float>(picture.width) / static_cast<float>(std::max(picture.height, 1));
    // Its near edge stays put, so a long count grows away from the weapon.
    const float out = 0.05f + width * 0.5f;
    const Vec3 at = palm + right * (right_hand ? -out : out) + above * 0.045f + ahead * 0.05f;
    return label_place(at, ahead, {width, height, 1}, eye);
}

// Where the word on an empty crossbow goes: just over the spot your other hand
// touches to reload it, facing you.
inline Mat4 reload_place(Vec3 spot, Vec3 ahead, Vec3 eye, const AmmoPicture& picture) {
    const float height = 0.025f * kLabelRoom;
    const float width = height * static_cast<float>(picture.width) / static_cast<float>(std::max(picture.height, 1));
    return label_place(spot + Vec3{0, 0.07f, 0}, normalize(ahead), {width, height, 1}, eye);
}

}  // namespace hvr
