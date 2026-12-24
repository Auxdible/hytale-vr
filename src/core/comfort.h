// Platform-free comfort logic: motion you didn't ask for, and one-tap presets.
#pragma once

#include <algorithm>
#include <cmath>

#include "settings.h"

namespace hvr {

// How much the view is being carried along without the stick: falling, a
// glider, a knockback, or drifting on after the stick is let go. Fed with
// Hytale's camera height and sideways movement each frame; gives 0..1, the
// same scale as the stick's push, for the comfort vignette.
struct CarriedMotion {
    // Blocks per second where it starts to count, and where it counts fully.
    static constexpr float kSideStart = 1.5f, kSideFull = 5.0f;
    static constexpr float kFallStart = 4.0f, kFallFull = 12.0f;
    static constexpr float kFallFor = 0.35f;  // seconds; a plain jump comes down sooner
    static constexpr float kJump = 60.0f;     // faster than this is a teleport, not motion

    float falling = 0;  // seconds spent coming down fast

    // dx, dy, dz: the camera's movement since the last frame. steering: the
    // stick or your own steps are moving you, so sideways motion is yours.
    float step(float dx, float dy, float dz, float dt, bool steering) {
        if (dt <= 0) return 0;
        const float side = std::sqrt(dx * dx + dz * dz) / dt, down = -dy / dt;
        if (side > kJump || std::fabs(down) > kJump) {
            falling = 0;
            return 0;
        }
        falling = down > kFallStart ? falling + dt : 0;
        float amount = 0;
        if (!steering) amount = (side - kSideStart) / (kSideFull - kSideStart);
        if (falling > kFallFor) amount = std::max(amount, (down - kFallStart) / (kFallFull - kFallStart));
        return std::clamp(amount, 0.0f, 1.0f);
    }
};

// One-tap comfort settings (World tab). Balanced is what a new install has.
enum class Comfort { Comfortable, Balanced, Off, Custom };

inline void apply_comfort(Settings& s, Comfort preset) {
    if (preset == Comfort::Custom) return;
    const bool off = preset == Comfort::Off, most = preset == Comfort::Comfortable;
    s.turn_mode = off ? 1 : 0;
    if (!off) s.snap_degrees = most ? 45.0f : 30.0f;
    s.vignette = off ? 0.0f : most ? 0.85f : 0.5f;
    s.vignette_carried = !off;
    s.wall_fade = !off;
    s.steady_view = !off;
}

// Which preset the settings match now.
inline Comfort comfort_preset(const Settings& s) {
    for (Comfort preset : {Comfort::Comfortable, Comfort::Balanced, Comfort::Off}) {
        Settings want = s;
        apply_comfort(want, preset);
        if (want.turn_mode == s.turn_mode && want.snap_degrees == s.snap_degrees && want.vignette == s.vignette &&
            want.vignette_carried == s.vignette_carried && want.steady_view == s.steady_view &&
            want.wall_fade == s.wall_fade)
            return preset;
    }
    return Comfort::Custom;
}

}  // namespace hvr
