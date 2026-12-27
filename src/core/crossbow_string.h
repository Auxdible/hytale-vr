// A crossbow's string: it snaps forward with a shot, comes back while Hytale
// loads, and stays back while there's an arrow in it. Hytale moves none of
// this itself. Platform-free.
#pragma once

#include <algorithm>

namespace hvr {

// Hytale gets ready for 0.8 s, then puts an arrow in every 0.3 s. The string
// is back a little before the first of them.
constexpr float kCrossbowPull = 1.0f;

struct CrossbowString {
    float back = 0;      // 0..1: how far the string is back
    float glow = 0;      // 0..1: brightest as it locks and as each arrow goes in
    bool arrow = false;  // an arrow lies on it

    struct Out {
        bool notch = false;   // it came back past another notch
        bool locked = false;  // it's all the way back now
        bool loaded = false;  // one more arrow went in behind the first
    };

    // loaded: arrows in it. started: a reload was asked for just now. can_load:
    // there are arrows to load.
    Out step(int loaded, bool started, bool can_load, float dt) {
        Out out;
        if (last < 0) {
            // Just taken in hand, as it is.
            last = loaded;
            back = loaded > 0 ? 1.0f : 0.0f;
            arrow = loaded > 0;
            return out;
        }
        glow = std::max(glow - dt * 2.5f, 0.0f);
        if (loaded < last) {
            // Shot. With more arrows in it, it's ready again right away.
            back = 0;
            arrow = false;
            glow = 0;
            pull = -1;
            wait = 0.12f;
        } else if (loaded > last && last > 0 && arrow) {
            glow = 1;
            out.loaded = true;
        }
        last = loaded;
        wait = std::max(wait - dt, 0.0f);
        const float before = back;
        if (loaded > 0) {
            pull = -1;
            if (wait <= 0) back = std::min(back + dt / 0.2f, 1.0f);
            if (back >= 1 && !arrow) {
                arrow = true;
                glow = 1;
                out.locked = before < 1;
            }
            return out;
        }
        arrow = false;
        if (started && can_load && pull < 0) pull = 0;
        if (pull >= 0) {
            pull += dt;
            // Evenly, as an arm pulls it; easing hides that it moves at all.
            back = std::max(back, std::min(pull / kCrossbowPull, 1.0f));
            out.locked = back >= 1 && before < 1;
            out.notch = !out.locked && static_cast<int>(back * kNotches) > static_cast<int>(before * kNotches);
            glow = out.locked ? 1.0f : std::max(glow, 0.35f * back);
            // No arrow came: you stopped it, or there were none.
            if (pull > kCrossbowPull + 1.0f) pull = -1;
        } else {
            back = std::max(back - dt / 0.3f, 0.0f);
        }
        return out;
    }

private:
    static constexpr int kNotches = 6;
    int last = -1;    // arrows in it before, negative before the first step
    float pull = -1;  // seconds into pulling it back, negative when nobody is
    float wait = 0;   // seconds it stays forward after a shot
};

}  // namespace hvr
