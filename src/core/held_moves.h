// Platform-free logic for Hytale moves that a plain click can't reach:
// ability buttons on a grip chord, charged moves released by a swing or
// throw, and what the plugin says about the held item and your character.
#pragma once

#include <cmath>
#include <cstdlib>
#include <string>

#include "vrmath.h"

namespace hvr {

// What the plugin says is held, and what your character is doing:
// "kind[+flag...]", e.g. "weapon+mounted" or "item+gliding+shield".
struct HeldState {
    std::string kind = "none";
    bool mounted = false;  // riding a boat, mount or seat: the stick steers it
    bool boat = false;       // what you ride is a boat, and you're at its oars
    bool passenger = false;  // or in a boat someone else rows
    bool gliding = false;  // a glider is open
    bool shield = false;   // a shield is ready to raise (in your off hand)
    bool crouching = false;  // Hytale has your character crouched
    bool creative = false;   // playing in Creative mode
    bool reload = false;     // a crossbow with room for more arrows
    bool empty = false;      // and none loaded
    bool throws = false;     // the plugin can throw it from your hand
    int loaded = 0, max_loaded = 0;  // "ammo<loaded>/<max>": shots in the weapon, 0 and 0 when it isn't loaded
    int spare = -1;                  // "spare<n>": shots left in your bag, -1 when the plugin doesn't say
    bool endless = false;            // "spare*": it doesn't use them up (Creative)
    float health = -1;       // "hp<health>/<max>", or -1 and 0 when the plugin doesn't say
    float max_health = 0;
    float stamina = -1, max_stamina = 0;  // "stamina<now>/<max>", likewise
    float mana = -1, max_mana = 0;        // "mana<now>/<max>", likewise
    int minutes = -1;                     // "time<minutes since midnight>", -1 when it doesn't say
};

// "<name><now>/<max>", the name being skip long.
inline void read_level(const std::string& flag, size_t skip, float& now, float& max) {
    const size_t slash = flag.find('/');
    if (slash == std::string::npos || slash <= skip) return;
    now = std::strtof(flag.c_str() + skip, nullptr);
    max = std::strtof(flag.c_str() + slash + 1, nullptr);
}

inline HeldState parse_held(const std::string& text) {
    HeldState state;
    size_t at = text.find('+');
    state.kind = text.substr(0, at);
    if (state.kind.empty()) state.kind = "item";
    while (at != std::string::npos) {
        const size_t next = text.find('+', at + 1);
        const std::string flag = text.substr(at + 1, next == std::string::npos ? std::string::npos : next - at - 1);
        if (flag == "mounted") state.mounted = true;
        else if (flag == "boat") state.boat = true;
        else if (flag == "passenger") state.passenger = true;
        else if (flag == "gliding") state.gliding = true;
        else if (flag == "shield") state.shield = true;
        else if (flag == "crouching") state.crouching = true;
        else if (flag == "creative") state.creative = true;
        else if (flag == "reload") state.reload = true;
        else if (flag == "empty") state.empty = true;
        else if (flag == "throws") state.throws = true;
        else if (flag == "spare*") state.endless = true;
        else if (flag.rfind("spare", 0) == 0 && flag.size() > 5) state.spare = std::atoi(flag.c_str() + 5);
        else if (flag.rfind("ammo", 0) == 0) {
            const size_t slash = flag.find('/');
            if (slash != std::string::npos && slash > 4) {
                state.loaded = std::atoi(flag.c_str() + 4);
                state.max_loaded = std::atoi(flag.c_str() + slash + 1);
            }
        }
        else if (flag.rfind("hp", 0) == 0) read_level(flag, 2, state.health, state.max_health);
        else if (flag.rfind("stamina", 0) == 0) read_level(flag, 7, state.stamina, state.max_stamina);
        else if (flag.rfind("mana", 0) == 0) read_level(flag, 4, state.mana, state.max_mana);
        else if (flag.rfind("time", 0) == 0 && flag.size() > 4) state.minutes = std::atoi(flag.c_str() + 4);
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

// The food in your hand, as a box in the hand's own frame (meters): what of it
// is out of your fist, so meat on a bone is eaten from its other end.
struct Morsel {
    bool known = false;
    Mat4 in_hand;  // the box's axes to the hand's
    Vec3 low, high;

    // fist_top: how far up the closed fingers go, when it's held in the fist.
    void set(const Mat4& axes, Vec3 l, Vec3 h, bool in_fist, float fist_top) {
        if (in_fist && h.y > fist_top) l.y = std::fmax(l.y, fist_top);
        known = l.x <= h.x && l.y <= h.y && l.z <= h.z;
        in_hand = axes, low = l, high = h;
    }

    // How far a point is from the food, 0 in it; negative when its shape isn't known.
    float distance(const Mat4& hand, Vec3 point) const {
        if (!known) return -1;
        const Vec3 p = transform_point(inverse_rigid(hand * in_hand), point);
        const Vec3 off{std::fmax(std::fmax(low.x - p.x, p.x - high.x), 0.0f),
                       std::fmax(std::fmax(low.y - p.y, p.y - high.y), 0.0f),
                       std::fmax(std::fmax(low.z - p.z, p.z - high.z), 0.0f)};
        return length(off);
    }
};

// Eating. Hytale's use button eats food only in Adventure mode and standing
// up; crouched, or in Creative, the same button places the food as a block.
// So your character stands up to eat, and the button waits until it has.
// It's the food that has to come to your mouth, not the hand under it:
//  - food at your mouth is always eaten, never placed (Creative can't eat, so
//    there it does nothing);
//  - with the use trigger, crouching in your room doesn't count, but the
//    crouch button does, so crouch button + use still places food.
struct FoodUse {
    static constexpr float kReach = 0.05f, kLeave = 0.10f;  // meters from the food to your mouth, in and out
    static constexpr float kPalm = 0.11f;                   // from your palm to food whose shape isn't known
    static constexpr float kStandUp = 0.15f;                // seconds for Hytale to see the crouch key go up

    struct Out {
        bool at_mouth = false;  // the triggers do nothing else meanwhile
        bool stand = false;     // keep the crouch key up
        bool eat = false;       // hold the use button (food at your mouth)
        bool wait = false;      // the use trigger waits
    };

    bool at_mouth = false;
    bool pressing = false;
    float stood = 0;  // seconds since the crouch key was last down

    // mouth_distance is from the food to your mouth (see Morsel), negative when not
    // tracked; crouch_key whether the crouch key was down last frame. Call
    // every frame, whatever is held.
    Out step(const HeldState& held, float mouth_distance, bool use_trigger, bool crouch_button, bool crouch_key,
             float dt) {
        Out out;
        stood = crouch_key ? 0 : stood + dt;
        at_mouth = held.kind == "food" && mouth_distance >= 0 && mouth_distance < (at_mouth ? kLeave : kReach);
        const bool by_trigger = held.kind == "food" && use_trigger && !crouch_button;
        out.at_mouth = at_mouth;
        if (held.creative || !(at_mouth || by_trigger)) {
            pressing = false;
            return out;
        }
        out.stand = true;
        // Once pressed it stays pressed: letting go would start the bite over.
        pressing = pressing || (!held.crouching && stood >= kStandUp);
        out.eat = at_mouth && pressing;
        out.wait = !pressing;
        return out;
    }
};

// The right grip is Hytale's interact (F), and a modifier: with it held, the
// face buttons are Hytale's ability buttons (as its controller layout holds a
// shoulder button for them), the turning stick's click (the right one's, unless
// the sticks are swapped) picks the block you point at and a sideways push of
// it rotates the block you're placing; a push up or down switches the off hand's item. The moving stick's click opens chat and
// the keyboard. Interact goes on a tap of the grip, or once it's held a moment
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
        bool offhand = false;  // the next item for the off hand
        bool keyboard = false;
        bool modifier = false;  // the grip is a modifier now: face buttons and stick are taken
    };

    // face: which of A, B, X, Y was pressed this frame (bits 0..3);
    // stick_click pressed this frame; stick_x the turning stick's sideways push;
    // stick_y its push up or down;
    // move_click the moving stick's click pressed this frame.
    Out step(bool grip, unsigned face, bool stick_click, float stick_x, float dt, bool move_click = false,
             float stick_y = 0) {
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
            if (move_click) out.keyboard = chorded = true;
            const float side = stick_x < 0 ? -stick_x : stick_x, up = stick_y < 0 ? -stick_y : stick_y;
            if (side < 0.35f && up < 0.35f) stick_armed = true;
            if ((side > 0.7f || up > 0.7f) && stick_armed) {
                (side >= up ? out.rotate_block : out.offhand) = chorded = true;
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
