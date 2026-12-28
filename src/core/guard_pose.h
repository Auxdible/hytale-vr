// How what you block with turns while Hytale blocks, as its own characters hold
// it: a shield faces ahead and a blade crosses in front of you. Your hand stays
// where it is, and your wrist still tips it. Platform-free.
#pragma once

#include <cmath>
#include <string>

#include "vrmath.h"

namespace hvr {

// Whether Hytale's use button blocks with it: swords, daggers, battleaxes,
// maces and spears do; axes, clubs and longswords have nothing there.
inline bool guards(const std::string& kind, const std::string& id) {
    if (kind != "weapon" && kind != "spear") return false;
    for (const char* without : {"Weapon_Axe", "Weapon_Club", "Weapon_Longsword", "Weapon_Claws"})
        if (id.rfind(without, 0) == 0) return false;
    return true;
}

// Level ahead of a head, or nothing when it looks straight up or down.
inline Vec3 level_ahead(const Mat4& head) {
    Vec3 ahead = transform_direction(head, {0, 0, -1});
    ahead.y = 0;
    return length(ahead) > 0.1f ? normalize(ahead) : Vec3{};
}

// The axes are an item's in the fist (+y up out of it, +z ahead, a shield's
// front +x). amount is how far into the block it is, 0 to 1.

// A shield swings around its handle to face ahead.
inline Mat4 guard_shield(const Mat4& axes, Vec3 ahead, float amount) {
    const Vec3 x = normalize(transform_direction(axes, {1, 0, 0})), y = normalize(transform_direction(axes, {0, 1, 0}));
    const Vec3 to = ahead - y * dot(ahead, y);
    if (amount <= 0 || length(to) < 0.2f) return axes;
    return axes * rotation_y(std::atan2(dot(cross(x, to), y), dot(x, to)) * amount);
}

// A blade crosses in front of you, its tip up and toward the other side.
// It keeps a little of where your wrist has it.
inline Mat4 guard_blade(const Mat4& axes, Vec3 ahead, bool right_hand, float amount) {
    if (amount <= 0 || length(ahead) < 0.1f) return axes;
    const Vec3 up{0, 1, 0};
    const Vec3 across = normalize(cross(ahead, up)) * (right_hand ? -1.0f : 1.0f);
    const float most = 0.8f * amount;
    Vec3 y = transform_direction(axes, up) * (1 - most) + normalize(across + up * 0.5f) * most;
    Vec3 z = transform_direction(axes, {0, 0, 1}) * (1 - most) + ahead * most;
    if (length(y) < 0.05f) return axes;
    y = normalize(y);
    z = z - y * dot(z, y);
    if (length(z) < 0.05f) return axes;
    z = normalize(z);
    const Vec3 columns[3] = {cross(y, z), y, z};
    Mat4 out = axes;
    for (int c = 0; c < 3; ++c) out.at(0, c) = columns[c].x, out.at(1, c) = columns[c].y, out.at(2, c) = columns[c].z;
    return out;
}

// A spear about to be thrown lies in the hand along the way you look, its tip
// ahead, instead of standing up out of the fist.
inline Mat4 throwing_pose(const Mat4& axes, Vec3 ahead, float amount) {
    if (amount <= 0 || length(ahead) < 0.1f) return axes;
    // Over the top on the way there, so a spear pointing back doesn't go through your arm.
    Vec3 y = transform_direction(axes, {0, 1, 0}) * (1 - amount) + normalize(ahead) * amount +
             Vec3{0, 1, 0} * (1.2f * amount * (1 - amount));
    if (length(y) < 0.05f) return axes;
    y = normalize(y);
    Vec3 z = transform_direction(axes, {0, 0, 1});
    z = z - y * dot(z, y);
    if (length(z) < 0.05f) z = cross(transform_direction(axes, {1, 0, 0}), y);
    z = normalize(z);
    const Vec3 columns[3] = {cross(y, z), y, z};
    Mat4 out = axes;
    for (int c = 0; c < 3; ++c) out.at(0, c) = columns[c].x, out.at(1, c) = columns[c].y, out.at(2, c) = columns[c].z;
    return out;
}

}  // namespace hvr
