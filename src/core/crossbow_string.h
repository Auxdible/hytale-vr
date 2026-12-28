// A crossbow's string: it snaps forward with a shot, comes back while Hytale
// loads, and stays back while there's an arrow in it. Hytale moves none of
// this itself. Platform-free.
#pragma once

#include <algorithm>

namespace hvr {

// Hytale gets ready for 0.8 s, then puts an arrow in every 0.3 s. The string
// is back a little before the first of them.
constexpr float kCrossbowPull = 1.0f;

// How far your hand pulls the string back to lock it, meters.
constexpr float kCrossbowDraw = 0.12f;

// Your other hand on a crossbow's string: its trigger takes the string, and
// pulled all the way back it locks, which is when Hytale's reload is pressed.
struct StringPull {
    bool holding = false;  // the trigger took the string and is still down, so it does nothing else
    float back = 0;        // 0..1: how far your hand has the string
    struct Out {
        bool took = false;    // the string, just now
        bool locked = false;  // it's all the way back: reload
    };

    // ready: a crossbow you could reload is in the other hand. at_string: this
    // hand is at its string. along: where this hand is along the stock, meters,
    // more toward the front.
    Out step(bool ready, bool down, bool pressed, bool at_string, float along) {
        Out out;
        if (!down) {
            *this = StringPull{};
            return out;
        }
        if (pressed && ready && at_string) holding = out.took = true, done = false, from = along;
        if (!holding) return out;
        if (!ready) {
            back = 0;
            done = true;
        } else if (!done) {
            back = std::clamp((from - along) / kCrossbowDraw, 0.0f, 1.0f);
            done = out.locked = back >= 1;
        }
        return out;
    }

private:
    float from = 0;     // where the hand took it
    bool done = false;  // locked, or the crossbow is gone: only letting go starts over
};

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
    // there are arrows to load. by_hand: how far your hand has the string, 0..1,
    // or negative when it doesn't hold it.
    Out step(int loaded, bool started, bool can_load, float dt, float by_hand = -1) {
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
            back = std::max({back, std::min(pull / kCrossbowPull, 1.0f), by_hand});
            out.locked = back >= 1 && before < 1;
            out.notch = !out.locked && static_cast<int>(back * kNotches) > static_cast<int>(before * kNotches);
            glow = out.locked ? 1.0f : std::max(glow, 0.35f * back);
            // No arrow came: you stopped it, or there were none.
            if (pull > kCrossbowPull + 1.0f) pull = -1;
        } else if (by_hand >= 0) {
            back = by_hand;
            out.locked = back >= 1 && before < 1;
            out.notch = !out.locked && static_cast<int>(back * kNotches) > static_cast<int>(before * kNotches);
            glow = out.locked ? 1.0f : std::max(glow, 0.35f * back);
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
