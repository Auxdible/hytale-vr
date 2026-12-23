// Platform-free logic for Hytale moves that a plain click can't reach:
// ability buttons on a grip chord, charged moves released by a swing or
// throw, and what the plugin says about the held item and your character.
#pragma once

#include <string>

namespace hvr {

// What the plugin says is held, and what your character is doing:
// "kind[+flag...]", e.g. "weapon+mounted" or "item+gliding+shield".
struct HeldState {
    std::string kind = "none";
    bool mounted = false;  // riding a boat, mount or seat: the stick steers it
    bool gliding = false;  // a glider is open
    bool shield = false;   // a shield is ready to raise (in your off hand)
};

inline HeldState parse_held(const std::string& text) {
    HeldState state;
    size_t at = text.find('+');
    state.kind = text.substr(0, at);
    if (state.kind.empty()) state.kind = "item";
    while (at != std::string::npos) {
        const size_t next = text.find('+', at + 1);
        const std::string flag = text.substr(at + 1, next == std::string::npos ? std::string::npos : next - at - 1);
        if (flag == "mounted") state.mounted = true;
        else if (flag == "gliding") state.gliding = true;
        else if (flag == "shield") state.shield = true;
        at = next;
    }
    return state;
}

// Held kinds whose attack is a held move in Hytale: held, it charges (a
// sword's thrust, a spear's throw, a staff's cast, a bomb's throw), and it
// goes off as the button is let go.
inline bool charges(const std::string& kind) {
    return kind == "weapon" || kind == "spear" || kind == "staff" || kind == "throw";
}

// Held kinds that leave your hand when the move goes off, so it should fly
// the way your hand threw it rather than where it pointed.
inline bool thrown(const std::string& kind) { return kind == "spear" || kind == "throw"; }

// Hold the trigger to charge, then swing or throw to let it go: a fast flick
// while the button has been held a moment lets the button go, and keeps it
// up until the trigger itself is let go. Before the flick, the button stays
// held through a short wait (for the camera to turn to the throw).
struct ChargeRelease {
    float held = 0;         // seconds the trigger has been down
    bool released = false;  // the flick let the button go; waiting for the trigger to come up
    int settle = 0;         // frames the button is still held before it goes up

    // Returns whether the button should be down this frame. flick is the hand
    // moving faster than a swing; settle_frames is how long to wait before the
    // release (0 to let go at once). Returns true for the frame a release
    // starts in fired.
    bool step(bool trigger, bool flick, float dt, int settle_frames, bool& fired) {
        fired = false;
        if (!trigger) {
            held = 0;
            released = false;
            settle = 0;
            return false;
        }
        held += dt;
        if (released) {
            if (settle > 0) {
                --settle;
                return true;
            }
            return false;
        }
        // A short grace so the press itself (or a quick tap) isn't read as the flick.
        if (flick && held >= 0.12f) {
            released = true;
            fired = true;
            settle = settle_frames;
            return settle > 0;
        }
        return true;
    }
};

// The right grip is Hytale's interact (F), and a modifier: with it held, the
// face buttons are Hytale's ability buttons (as its controller layout holds a
// shoulder button for them), the right stick's click picks the block you
// point at and a sideways push of the right stick rotates the block you're
// placing. Interact goes on a tap of the grip, or once it's held a moment
// without another button.
struct GripChord {
    bool down = false;
    bool chorded = false;     // another button went with this grip press
    float held = 0;
    int tap_frames = 0;       // a tap of the grip: frames left to hold interact
    bool stick_armed = true;  // the stick came back to the middle since its last push

    struct Out {
        bool interact = false;  // hold Hytale's interact key this frame
        int ability = -1;       // 0..3: an ability button was pressed this frame
        bool pick_block = false;
        bool rotate_block = false;
        bool modifier = false;  // the grip is a modifier now: face buttons and stick are taken
    };

    // face: which of A, B, X, Y was pressed this frame (bits 0..3);
    // stick_click pressed this frame; stick_x the right stick's sideways push.
    Out step(bool grip, unsigned face, bool stick_click, float stick_x, float dt) {
        Out out;
        if (grip && !down) {
            down = true;
            chorded = false;
            held = 0;
        }
        if (down && grip) {
            held += dt;
            out.modifier = true;
            for (int i = 0; i < 4; ++i)
                if (face & (1u << i)) {
                    if (out.ability < 0) out.ability = i;
                    chorded = true;
                }
            if (stick_click) out.pick_block = chorded = true;
            if (stick_x > -0.35f && stick_x < 0.35f) stick_armed = true;
            if ((stick_x > 0.7f || stick_x < -0.7f) && stick_armed) {
                out.rotate_block = chorded = true;
                stick_armed = false;
            }
            // Held a moment on its own: interact is held, for anything Hytale holds it for.
            out.interact = !chorded && held >= 0.3f;
        }
        if (!grip && down) {
            down = false;
            if (!chorded && held < 0.3f) tap_frames = 4;
            stick_armed = true;
        }
        if (tap_frames > 0) {
            --tap_frames;
            out.interact = true;
        }
        return out;
    }
};

}  // namespace hvr
