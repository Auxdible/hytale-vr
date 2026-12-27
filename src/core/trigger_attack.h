// Attacks with the trigger instead of a swing: Hytale's click for them, and
// the streak that shows where they went. Platform-free.
#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

#include "swing_trail.h"
#include "vrmath.h"

namespace hvr {

// A melee weapon's attack button. Hytale strikes with most of them only as the
// button is let go, and turns it into a held move if that takes longer than a
// blink (0.17 s with a sword), so the same pull of a trigger did one or the
// other. Here a pull is always a short click, which strikes at once, and
// keeping the trigger down presses again to charge the held move.
struct TriggerStrike {
    static constexpr float kClick = 0.06f;  // seconds the button is down for a strike
    static constexpr float kRest = 0.3f;    // up after it, before a trigger still down charges

    enum class Phase { Idle, Click, Rest, Charge } phase = Phase::Idle;
    float t = 0;         // seconds in this phase (a click counts once Hytale has the button)
    int seen = 0;        // frames Hytale has had the click
    bool again = false;  // the trigger was pulled again during the click
    bool counted = false;

    struct Out {
        bool button = false;
        bool charging = false;  // the button is down for a held move
        bool struck = false;    // the click has just reached Hytale
    };

    // pressed: the trigger went down this frame. went: Hytale had the attack
    // button down last frame (it waits for the camera).
    Out step(bool down, bool pressed, bool went, float dt) {
        Out out;
        if (phase == Phase::Click) {
            if (pressed) again = true;
            if (went) {
                out.struck = !counted;
                counted = true;
                t += dt, ++seen;
            }
            if (seen < 2 || t < kClick) {
                out.button = true;
                return out;
            }
            phase = Phase::Rest, t = 0;
            return out;
        }
        t += dt;
        if (phase == Phase::Rest) {
            // Hytale needs a moment to see the button up.
            if ((pressed || again) && t >= 0.03f) return click();
            again = again || pressed;
            if (!down && !again) phase = Phase::Idle;
            else if (down && t >= kRest) phase = Phase::Charge, t = 0;
        } else if (phase == Phase::Charge) {
            if (!down) phase = Phase::Idle;
        } else if (pressed) {
            return click();
        }
        out.button = out.charging = phase == Phase::Charge;
        return out;
    }

private:
    Out click() {
        *this = TriggerStrike{};
        phase = Phase::Click;
        return {true, false, false};
    }
};

// The streak of an attack your hand didn't make: a cut across the way it went,
// from alternate sides, or a stab along it. It starts from your hand and
// moves with it.
class StrikeStreak {
public:
    static constexpr float kTime = 0.12f;  // seconds the cut takes

    // The last one started less than this long ago (seconds).
    bool recent(float within) const { return age_ < within; }

    void start(bool stab) {
        stab_ = stab;
        side_ = -side_;
        age_ = 0;
        trail_.clear();
    }

    void clear() {
        trail_.clear();
        age_ = 1e3f;
    }

    // from: your hand. way: where the attack goes. reach: how long the blade
    // is, meters. All in standing space.
    void step(Vec3 from, Vec3 way, float reach, float dt, std::vector<TrailVertex>& out) {
        out.clear();
        if (age_ > kTime + SwingTrail::kLife) {
            age_ += dt;
            return;
        }
        way = normalize(way);
        // Sideways, and up as seen along the attack.
        const Vec3 level = std::fabs(way.y) > 0.95f ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
        const Vec3 right = normalize(cross(way, level)), up = cross(right, way);
        // In small steps, so that few frames a second still make an arc.
        constexpr int kSteps = 6;
        const float part = dt / kSteps;
        for (int i = 0; i < kSteps; ++i) {
            age_ += part;
            const float x = std::clamp(age_ / kTime, 0.0f, 1.0f), done = x * x * (3 - 2 * x);
            Vec3 inner, tip;
            if (stab_) {
                const Vec3 at = from + way * (reach * (0.35f + 0.9f * done));
                inner = at - up * 0.05f, tip = at + up * 0.05f;
            } else {
                const float a = (done - 0.5f) * 2.3f;  // about 130 degrees in all
                const Vec3 across = right * (0.87f * side_) - up * 0.5f;  // and down
                const Vec3 blade = way * std::cos(a) + across * std::sin(a);
                inner = from + blade * (0.4f * reach), tip = from + blade * reach;
            }
            trail_.step(inner, tip, 1.0f, part);
        }
        trail_.build(out);
    }

private:
    SwingTrail trail_;
    float age_ = 1e3f, side_ = 1;
    bool stab_ = false;
};

}  // namespace hvr
