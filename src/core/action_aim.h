// While you attack or use something, Hytale's camera turns to what your hand
// points at, and Hytale draws only what that camera faces. These keep it away
// from where you look for as few frames as the action allows. Platform-free.
#pragma once

#include <string>

#include "vrmath.h"

namespace hvr {

// What has to be on target only as the button goes down and as it comes up:
// between those, a swing or a throw is just being charged.
inline bool aims_at_ends(const std::string& kind) { return kind == "weapon" || kind == "spear" || kind == "throw"; }

// How far off its target the camera may be for the action to land, radians: a
// melee swing sweeps a wide arc, everything else goes along the camera.
inline float aim_slack(const std::string& kind) { return kind == "weapon" ? 0.35f : 0.0f; }

// One held button of something that aims at its ends.
struct HeldAim {
    static constexpr int kPress = 5;   // frames on target as it goes down
    static constexpr int kLetGo = 10;  // most frames the button waits for the camera as it comes up
    int pressed = 0;                   // frames the button has been through to Hytale
    int letting = 0;                   // frames it has waited to come up

    struct Out {
        bool button = false;
        bool exact = false;  // the camera has to be on target now
    };

    // button: whether it should be down. pressing: it's through to Hytale.
    // ready: the camera is on target. release_aims: letting go is what shoots.
    Out step(bool button, bool pressing, bool ready, bool release_aims) {
        if (button) {
            letting = 0;
            if (pressing) ++pressed;
            return {true, pressed <= kPress};
        }
        if (release_aims && pressed > kPress && !ready && letting < kLetGo) {
            ++letting;
            return {true, true};
        }
        pressed = letting = 0;
        return {};
    }
};

// Whether the way the plugin says to look is toward what the hand's ray
// reaches. Both from Hytale's eye and in its axes; origin and direction are the
// hand's, distance how far along it the target is. A plugin that mistakes the
// axes answers with the mirror image, which would turn the camera around.
inline bool aim_answer_plausible(const Vec3& look, const Vec3& origin, const Vec3& direction, float distance) {
    if (distance < 0 || length(look) < 0.5f) return false;
    float best = -1;
    for (int i = 0; i <= 3; ++i) {
        const Vec3 at = origin + normalize(direction) * (distance + 0.2f * static_cast<float>(i));
        if (length(at) < 0.4f) return true;  // too close to the eye to tell
        best = std::fmax(best, dot(normalize(at), normalize(look)));
    }
    return best > 0.96f;  // about 16 degrees
}

}  // namespace hvr
