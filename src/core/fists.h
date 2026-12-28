// Punching with an empty hand: your other hand's fist, whether the main one is
// empty too or holds something. Platform-free.
#pragma once

#include <cmath>

#include "vrmath.h"

namespace hvr {

// Whether a fast hand beside a held item is a punch: ahead, or down at the
// ground. Pulling a bow's string and reaching over your shoulder go back or up.
inline bool throws_punch(Vec3 velocity, Vec3 look) {
    const float speed = length(velocity);
    if (!(speed > 0.01f)) return false;
    const Vec3 way = velocity * (1 / speed);
    const float ahead = dot(way, look);
    return ahead > 0.25f || (way.y < -0.5f && ahead > -0.3f);
}

// The other hand's trigger with both hands empty: a punch as it's pulled, and
// again and again while it's down, about as often as Hytale punches.
struct FistTrigger {
    static constexpr float kEvery = 0.4f;  // seconds
    float rest = 0;

    bool step(bool can, bool down, float dt) {
        rest = std::fmax(0.0f, rest - dt);
        if (!can || !down || rest > 0) return false;
        rest = kEvery;
        return true;
    }
};

}  // namespace hvr
