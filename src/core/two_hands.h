// Where your hands go on a held item, and pointing it with both of them.
// Platform-free.
//
// Places are in the item's axes, meters: +x to your left, +y up out of the
// fist (for something pointed, its top), +z ahead.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "vrmath.h"

namespace hvr {

// How you moved an item's grip areas from the menu, kept for that item.
// Centimeters at item size 1, from where they'd be by themselves.
struct GripEdit {
    enum Second { Auto = 0, Always = 1, Never = 2 };
    Vec3 grip;              // where on the item your hand holds it
    float tilt = 0;         // degrees the item leans up (+) or down in your hand
    int second = Auto;      // whether your other hand can take hold of it
    Vec3 second_at;         // where
    float second_longer = 0;
    Vec3 spot;              // a bow's string, or where a crossbow is reloaded
    // What it was made since: 1 items being brought to the hand
    // (HeldItem::regrip), 2 long handles being held higher up (raised).
    static constexpr int kNow = 2;
    int since = kNow;

    bool second_moved() const { return length(second_at) > 0.01f || second_longer > 0.01f; }
    bool empty() const {
        return length(grip) < 0.01f && std::fabs(tilt) < 0.01f && second == Auto && !second_moved() &&
               length(spot) < 0.01f;
    }
};

// Settings::item_grips: "item:numbers" pairs separated by commas, an item by
// its number in item_fixes, the numbers separated by slashes. The 13th is
// GripEdit::since.
inline GripEdit grip_edit(const std::string& edits, int item) {
    GripEdit edit;
    const std::string key = std::to_string(item) + ":";
    size_t at = 0;
    while (at < edits.size() && edits.compare(at, key.size(), key) != 0) {
        at = edits.find(',', at);
        if (at == std::string::npos) return edit;
        ++at;
    }
    if (at >= edits.size()) return edit;
    float v[13] = {};
    const char* p = edits.c_str() + at + key.size();
    for (float& out : v) {
        char* end = nullptr;
        out = std::strtof(p, &end);
        if (end == p || !std::isfinite(out)) out = 0;
        out = std::clamp(out, -200.0f, 200.0f);
        if (*end != '/') break;
        p = end + 1;
    }
    edit.grip = {v[0], v[1], v[2]};
    edit.tilt = v[3];
    edit.second = std::clamp(static_cast<int>(v[4]), 0, 2);
    edit.second_at = {v[5], v[6], v[7]};
    edit.second_longer = std::max(v[8], 0.0f);
    edit.spot = {v[9], v[10], v[11]};
    edit.since = std::clamp(static_cast<int>(v[12]), 0, GripEdit::kNow);
    return edit;
}

inline void set_grip_edit(std::string& edits, int item, const GripEdit& edit) {
    std::string kept;
    const std::string key = std::to_string(item) + ":";
    for (size_t at = 0; at < edits.size();) {
        size_t end = edits.find(',', at);
        if (end == std::string::npos) end = edits.size();
        const std::string pair = edits.substr(at, end - at);
        if (!pair.empty() && pair.compare(0, key.size(), key) != 0) kept += (kept.empty() ? "" : ",") + pair;
        at = end + 1;
    }
    if (!edit.empty()) {
        char text[288];
        std::snprintf(text, sizeof(text), "%.1f/%.1f/%.1f/%.1f/%d/%.1f/%.1f/%.1f/%.1f/%.1f/%.1f/%.1f/%d", edit.grip.x,
                      edit.grip.y, edit.grip.z, edit.tilt, edit.second, edit.second_at.x, edit.second_at.y,
                      edit.second_at.z, edit.second_longer, edit.spot.x, edit.spot.y, edit.spot.z,
                      edit.since);
        kept += (kept.empty() ? "" : ",") + key + text;
    }
    edits = kept;
}

// An edit from before the mod moved an item by itself, made to fit how it is
// now: where you put an item, it stays. regrip and raised: how far it was moved,
// cm (see GripEdit::since).
inline GripEdit keep_place(GripEdit edit, Vec3 regrip, Vec3 raised) {
    if (length(edit.grip) > 0.01f) {
        if (edit.since < 1) edit.grip = edit.grip + regrip;
        if (edit.since < 2) edit.grip = edit.grip + raised;
    }
    edit.since = GripEdit::kNow;
    return edit;
}

// The nearest point to p on the line from a to b.
inline Vec3 nearest_on(Vec3 a, Vec3 b, Vec3 p) {
    const Vec3 way = b - a;
    const float square = dot(way, way);
    return square < 1e-8f ? a : a + way * std::clamp(dot(p - a, way) / square, 0.0f, 1.0f);
}

// Turns by an angle about a unit axis.
inline Mat4 rotation_about(Vec3 axis, float angle) {
    const float c = std::cos(angle), s = std::sin(angle), t = 1 - c;
    Mat4 m;
    m.at(0, 0) = t * axis.x * axis.x + c, m.at(0, 1) = t * axis.x * axis.y - s * axis.z, m.at(0, 2) = t * axis.x * axis.z + s * axis.y;
    m.at(1, 0) = t * axis.x * axis.y + s * axis.z, m.at(1, 1) = t * axis.y * axis.y + c, m.at(1, 2) = t * axis.y * axis.z - s * axis.x;
    m.at(2, 0) = t * axis.x * axis.z - s * axis.y, m.at(2, 1) = t * axis.y * axis.z + s * axis.x, m.at(2, 2) = t * axis.z * axis.z + c;
    return m;
}

// The shortest turn, or part of it, from one unit direction to another.
inline Mat4 turn_toward(Vec3 from, Vec3 to, float part = 1) {
    const Vec3 side = cross(from, to);
    const float s = length(side), angle = std::atan2(s, dot(from, to));
    if (s < 1e-6f) return Mat4{};
    return rotation_about(side * (1 / s), angle * part);
}

// An item held with both hands: turned about your main hand's fist until the
// place your other hand holds is where that hand is. It keeps the roll your
// main hand gives it. fist and held are in the item's axes, item and other in
// the room; part 0 leaves it to the main hand, 1 is all the way.
inline Mat4 point_with_both(const Mat4& item, Vec3 fist, Vec3 held, Vec3 other, float part) {
    const Vec3 at = transform_point(item, fist);
    const Vec3 from = transform_point(item, held) - at, to = other - at;
    if (part <= 0 || length(from) < 0.01f || length(to) < 0.01f) return item;
    return translation(at) * turn_toward(normalize(from), normalize(to), part) * translation(Vec3{} - at) * item;
}

// How much your other hand steers, by how far the hands are apart (meters).
// Side by side, a small tremble would swing the whole item, so there it only
// comes along.
inline float two_hand_weight(float apart) { return std::clamp((apart - 0.07f) / 0.08f, 0.0f, 1.0f); }

// Takes the tremble out of where an item points: steady while it's nearly
// still, and out of the way once it moves.
struct SteadyAim {
    bool have = false;
    Vec3 way;
    float speed = 0;  // radians per second, smoothed

    Vec3 step(Vec3 to, float dt) {
        if (!have || dt <= 0) {
            have = true, speed = 0;
            return way = to;
        }
        const float turned = std::atan2(length(cross(way, to)), dot(way, to));
        const float ease = 1 - std::exp(-dt * 12.0f);
        speed += (turned / dt - speed) * ease;
        const float follow = 1 - std::exp(-dt * (18.0f + 160.0f * speed));
        return way = normalize(transform_direction(turn_toward(way, to, follow), way));
    }
};

// The grip button of your other hand: taking hold of the item when it's
// pressed at a grip area, and otherwise its usual work. Once it took hold it
// does nothing else until it's let go, whatever happens to the item.
struct GrabButton {
    bool was_down = false;
    bool holding = false;
    bool took = false;  // it took hold just now

    // Returns whether the button is taken, so it doesn't crouch or interact.
    bool step(bool down, bool can_grab) {
        took = down && !was_down && can_grab;
        if (took) holding = true;
        if (!down) holding = false;
        was_down = down;
        return holding;
    }
};

}  // namespace hvr
