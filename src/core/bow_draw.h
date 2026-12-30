// Drawing a bow by hand. Hytale's bows shoot harder the longer their button is
// held, whatever your hands do, so a shot let go before Hytale has caught up
// with your pull is held until it has. Platform-free.
#pragma once

#include <algorithm>
#include <iterator>

#include "vrmath.h"

namespace hvr {

// How long Hytale draws to reach each strength, seconds.
constexpr float kBowSteps[] = {0.1f, 0.3f, 0.6f, 0.9f, 1.2f};
constexpr int kBowStepCount = static_cast<int>(std::size(kBowSteps));
// From pressing the button until Hytale starts counting: it takes the arrow
// first (0.1 s), and the press takes a frame or two to arrive.
constexpr float kBowLead = 0.17f;
// With the server plugin, Hytale's bows reach full strength this fast instead
// (the plugin's BowSteps.QUICK), so your pull is what counts.
constexpr float kQuickDraw = 0.18f;
// How long the button has to be held for each strength. A quick bow's steps are
// close together, so a weak shot leaves early in its step, and a full one a
// little late, in case a frame was.
constexpr float bow_hold(int step, bool quick) {
    if (!quick) return kBowLead + kBowSteps[step];
    return 0.15f + kBowSteps[step] * kQuickDraw / kBowSteps[kBowStepCount - 1] + (step == kBowStepCount - 1 ? 0.04f : 0.0f);
}
constexpr float kFullPower = 0.38f;  // meters of pull: the string stops there, and a shot is as hard as it can be

// Where the string is while a hand holds it: with the fingers, but no further
// from the bow than a full pull. Only what's drawn; the pull itself is the hand's.
inline Vec3 drawn_string(Vec3 grip, Vec3 fingers) {
    const Vec3 back = fingers - grip;
    const float pull = length(back);
    return pull > kFullPower ? grip + back * (kFullPower / pull) : fingers;
}

// The way the arrow points as it's drawn: from your fingers on the string to
// where it lies on the hand that holds the bow. That's beside the grip, toward
// the bow's top, so with the bow held sideways it's not the way from hand to hand.
inline Vec3 arrow_line(Vec3 grip, Vec3 fingers, Vec3 rest) {
    const Vec3 way = rest - drawn_string(grip, fingers);
    return length(way) > 0.01f ? normalize(way) : Vec3{0, 0, -1};
}

// The strength a pull (meters) asks for, 1 to 5. The last fifth or so of the
// way is all full strength, so short arms and a hand at the cheek reach it.
inline int bow_strength(float pull) {
    const float part = std::clamp(pull / kFullPower, 0.0f, 1.0f);
    return std::clamp(1 + static_cast<int>(part * (kBowStepCount - 1) + 0.001f), 1, kBowStepCount);
}

struct BowDraw {
    bool nocked = false;     // the string hand has the string
    bool drawn = false;      // Hytale is drawing: its attack button is held
    bool letting_go = false; // you let go, and the arrow leaves once Hytale is as far as you pulled
    float buzz = 0;          // seconds to the next creak in the string hand
    float held = 0;          // seconds the button has been through to Hytale
    int step = 0;            // how many of its strengths have passed
    int ready = 0;           // the strength a shot would have now: as far as you and Hytale both are
    int wanted = 0;          // the strength you let go at
    float from = 0;          // how far the string hand was when it took the string
    float rest = 0;          // seconds before the next draw, so Hytale sees the button up
    bool quick = false;      // Hytale draws as fast as you do; only change it between shots
    bool carrying = false;   // an arrow from over your shoulder is in the string hand, on its way to the string

    struct Out {
        bool took = false;     // the string, just now
        bool stepped = false;  // Hytale reached the next strength
        bool stronger = false; // a shot now would be one strength harder than a moment ago
        bool let_go = false;   // your hand let go of the string
    };

    // grab_down, grab_pressed: the string hand's trigger. at_string: that hand
    // is where the string is. pull: meters between the hands. pressing: the
    // button is through to Hytale. on_target: Hytale's camera looks where the
    // bow points; the arrow waits a moment for that too.
    Out step_draw(bool tracked, bool grab_down, bool grab_pressed, bool at_string, float pull, bool pressing,
                  bool on_target, float dt) {
        Out out;
        rest = std::max(rest - dt, 0.0f);
        if (drawn && pressing) held += dt;
        while (drawn && step < kBowStepCount && held >= bow_hold(step, quick)) ++step, out.stepped = true;
        if (letting_go) {
            late += dt;
            if (step >= wanted && (on_target || late > 0.3f)) finish();
            return out;
        }
        if (tracked && grab_down) {
            // An arrow you carry goes on the string as it gets there.
            if (!nocked && (grab_pressed || carrying) && at_string)
                nocked = out.took = true, carrying = false, from = pull;
            // Hytale starts as soon as you pull, for the best chance to keep
            // up. A quick bow waits for a real pull, or a tug would shoot hard.
            if (nocked && !drawn && rest <= 0 && (pull > from + (quick ? 0.1f : kTug) || pull > 0.3f)) drawn = true;
            last_pull = pull;
            if (drawn) {
                const int now = std::min(step, bow_strength(pull));
                if (now > ready) ready = now, out.stronger = true;
                // A hand that shakes at a step's edge doesn't lose it.
                else ready = std::min(ready, std::min(step, bow_strength(pull + 0.03f)));
            }
            return out;
        }
        carrying = false;
        if (quick && nocked && rest <= 0 && last_pull > from + kTug) drawn = true;  // a short tug shoots too
        if (drawn) {
            out.let_go = true;
            nocked = false;
            letting_go = true;
            wanted = bow_strength(last_pull);
            if (step >= wanted && on_target) finish();
        } else {
            nocked = false;
        }
        return out;
    }

    // Pulled as far as it counts: more changes nothing.
    bool full() const { return nocked && drawn && ready == kBowStepCount; }

    // How strong a shot would be now, 0 to 1, rising smoothly between steps.
    float power() const {
        return std::clamp((held - kBowLead) / (bow_hold(kBowStepCount - 1, quick) - kBowLead), 0.0f, 1.0f);
    }

private:
    static constexpr float kTug = 0.03f;  // meters of pull before it's a shot
    float last_pull = 0;
    float late = 0;  // seconds since you let go
    void finish() {
        const bool was_quick = quick;
        *this = BowDraw{};
        quick = was_quick;
        rest = 0.12f;
    }
};

}  // namespace hvr
