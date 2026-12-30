// Your things hanging on your body: how each is turned and where it sits at
// the places BodyGrab takes them from. Platform-free.
#pragma once

#include <algorithm>
#include <cmath>
#include <string>

#include "blocky_model.h"
#include "body_grab.h"
#include "vrmath.h"

namespace hvr {

// How an item hangs, by the plugin's kind for it.
enum class Hang {
    Blade,    // by its handle, the rest hanging down
    Upright,  // standing up out of its place: tools, staffs, spears
    Bow,      // its string against you
    Aimed,    // along its barrel
    Lump,     // anything else, as it is in your hand
};
inline Hang hang_of(const std::string& kind) {
    if (kind == "weapon") return Hang::Blade;
    if (kind == "bow") return Hang::Bow;
    if (kind == "crossbow" || kind == "gun") return Hang::Aimed;
    if (kind == "tool" || kind == "drill" || kind == "farm" || kind == "staff" || kind == "spear") return Hang::Upright;
    return Hang::Lump;
}

// Where an item is at a place, from its mesh as it sits in a hand (see
// held_item.h: +Y up out of the fist, +Z ahead) to your body's axes (see
// on_body). mesh: its bounds. unit: meters per unit of it.
inline Mat4 gear_pose(const std::string& kind, const blocky::Bounds& mesh, float unit, int place, int main_hand,
                      float hip_drop) {
    constexpr float kDegree = 3.14159265f / 180.0f;
    const float main = main_hand == 1 ? 1.0f : -1.0f;
    const float side = place == kMainShoulder || place == kMainHip ? main : -main;
    const bool back = is_shoulder(place);
    const Hang hang = hang_of(kind);
    // In a hand, ahead is -z of the body.
    const Mat4 ahead = rotation_y(180 * kDegree);
    Mat4 turn = ahead;
    Vec3 hook;      // the point of the item that goes to `at`, in its own units
    Vec3 at = back ? Vec3{side * 0.19f, 0.03f, 0} : Vec3{0, 0.10f - hip_drop, -0.03f};
    const Vec3 middle = mesh.center();
    if (back) {
        // Across your back, its top over the shoulder you reach behind.
        const Mat4 lean = rotation_z(-side * 28 * kDegree);
        if (hang == Hang::Blade) {
            turn = lean * rotation_x(180 * kDegree) * ahead;
        } else if (hang == Hang::Aimed) {
            turn = lean * rotation_x(90 * kDegree) * ahead;
            hook = {middle.x, middle.y, mesh.high.z - std::min(0.15f / unit, 0.4f * mesh.extent().z)};
        } else if (hang == Hang::Lump) {
            hook = middle;
        } else {
            turn = hang == Hang::Bow ? lean : lean * ahead;
            hook = {0, mesh.high.y - std::min(0.15f / unit, 0.4f * mesh.extent().y), 0};
        }
    } else if (hang == Hang::Blade) {
        turn = rotation_x(125 * kDegree) * ahead;  // the tip down behind you
    } else if (hang == Hang::Aimed) {
        turn = rotation_x(-75 * kDegree) * ahead;
    } else if (hang == Hang::Upright) {
        // The head at your belt, the handle down along your leg.
        turn = rotation_x(8 * kDegree) * ahead;
        hook = {0, mesh.high.y - 0.05f / unit, middle.z};
    } else {
        hook = middle;
    }
    // Against your body, not in it: its near side touches.
    blocky::Bounds box;
    for (int corner = 0; corner < 8; ++corner) {
        const Vec3 p{corner & 1 ? mesh.high.x : mesh.low.x, corner & 2 ? mesh.high.y : mesh.low.y,
                     corner & 4 ? mesh.high.z : mesh.low.z};
        box.add(transform_direction(turn, (p - hook) * unit));
    }
    if (back) at.z = 0.13f - box.low.z;
    else at.x = side > 0 ? 0.17f - box.low.x : -0.17f - box.high.x;
    return translation(at) * turn * scale({unit, unit, unit}) * translation(hook * -1.0f);
}

// From your body's axes to the room, the other way round from on_body.
inline Mat4 body_frame(const Mat4& head, float yaw) {
    return translation(neck_of(head)) * rotation_y(yaw);
}

}  // namespace hvr
