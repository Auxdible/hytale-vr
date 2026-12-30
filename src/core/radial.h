// The radial menu: hold a button, push a stick toward a slice, let go to pick
// it. Platform-free; what a slice does is up to the caller.
#pragma once

#include <cmath>
#include <vector>

#include "settings.h"

namespace hvr {

// The slices, clockwise from the top.
// Which of them there are is the player's choice, a bit for each in
// radial_shown; new ones go at the end.
enum class RadialAction { Chat, Map, Players, Drop, OffHand, Creative, Command, Voice, Emotes, GameMode, Screenshot, Inventory };
constexpr const char* kRadialLabels[] = {"Chat", "Map", "Players", "Drop item", "Off hand", "Creative\ntools", "Command",
                                         "Voice\non or off", "Emotes", "Game\nmode", "Screenshot", "Inventory"};
constexpr int kRadialSlices = sizeof(kRadialLabels) / sizeof(kRadialLabels[0]);

inline std::vector<RadialAction> radial_slices(int shown) {
    std::vector<RadialAction> out;
    for (int i = 0; i < kRadialSlices; ++i)
        if (shown >> i & 1) out.push_back(static_cast<RadialAction>(i));
    return out;
}

// Which slice a stick push (x right, y up) points at. Once in a slice, the
// push has to go a little past its edge to leave it.
inline int radial_slice(float x, float y, int slices, int now) {
    const float turn = 2 * 3.14159265f, width = turn / static_cast<float>(slices);
    const float angle = std::atan2(x, y);  // 0 at the top, growing clockwise
    if (now >= 0) {
        const float off = std::remainder(angle - width * static_cast<float>(now), turn);
        if (std::fabs(off) < width * 0.5f + 0.1f) return now;
    }
    const int slice = static_cast<int>(std::lround(angle / width));
    return (slice % slices + slices) % slices;
}

struct RadialMenu {
    // A shorter press is a tap, which opens the VR menu as it always did.
    static constexpr float kOpenAfter = 0.22f;
    static constexpr float kPush = 0.6f, kMiddle = 0.35f;
    // The stick springs back about when the button comes up, so a slice stays
    // chosen this long after the stick leaves it.
    static constexpr float kLinger = 0.15f;
    // At most this long after it closes, the stick still turns nothing.
    static constexpr float kSettle = 1.0f;

    bool was_down = false;
    bool pending = false;  // the button went down where the menu can open
    bool open = false;
    int hover = -1;
    float held = 0, centered = 0, settling = 0;

    struct Out {
        bool tap = false;     // a short press
        bool opened = false;  // it opened this frame
        bool moved = false;   // onto another slice this frame
        int pick = -1;        // the slice picked this frame
        bool muted = false;   // the controllers do nothing in Hytale this frame
    };

    // allowed: the menu can open here; elsewhere the button acts as soon as
    // it's pressed. busy: a trigger is held, and opening would let it go.
    Out step(bool allowed, bool busy, bool button, float x, float y, float dt, int slices = kRadialSlices) {
        Out out;
        const bool pressed = button && !was_down;
        was_down = button;
        const float push = std::sqrt(x * x + y * y);
        if (!allowed) {
            out.tap = pressed;
            pending = open = false;
            hover = -1;
            settling = 0;
            return out;
        }
        if (pressed) {
            pending = true;
            held = 0;
        }
        if (pending && !button) {
            pending = false;
            out.tap = true;
        } else if (pending && !busy && (held += dt) >= kOpenAfter) {
            pending = false;
            open = out.opened = true;
            hover = -1;
            centered = 0;
        }
        if (open) {
            out.muted = true;
            if (!button) {
                open = false;
                out.pick = hover;
                settling = kSettle;
                return out;
            }
            if (push >= kPush) {
                const int slice = radial_slice(x, y, slices, hover);
                out.moved = slice != hover;
                hover = slice;
                centered = 0;
            } else if (push < kMiddle && (centered += dt) >= kLinger) {
                hover = -1;
            }
        } else if (settling > 0) {
            // The push that picked a slice mustn't turn you too.
            settling = push < kMiddle ? 0 : settling - dt;
            out.muted = settling > 0;
        }
        return out;
    }
};

// A second radial that stays up by itself: push the stick toward a slice and
// let the stick go to pick it.
struct StickRadial {
    bool open = false;
    bool ready = false;  // the stick has been in the middle since it opened
    int hover = -1;

    void show() { *this = {true, false, -1}; }

    struct Out {
        bool moved = false;  // onto another slice this frame
        int pick = -1;       // the slice picked this frame
    };
    // close: a button that shuts it without picking.
    Out step(bool close, float x, float y, int slices) {
        Out out;
        if (!open) return out;
        const float push = std::sqrt(x * x + y * y);
        if (close || slices <= 0) {
            *this = {};
        } else if (push >= RadialMenu::kPush && ready) {
            const int slice = radial_slice(x, y, slices, hover);
            out.moved = slice != hover;
            hover = slice;
        } else if (push < RadialMenu::kMiddle) {
            ready = true;
            if (hover >= 0) {
                out.pick = hover;
                *this = {};
            }
        }
        return out;
    }
};

}  // namespace hvr
