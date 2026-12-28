// Taking things off your body: a weapon from over your shoulder, a tool from
// your hip. Your body isn't tracked, so where it is follows from your head.
// Platform-free.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <initializer_list>
#include <string>
#include <vector>

#include "stereo_math.h"
#include "vrmath.h"

namespace hvr {

// What's in the hotbar, as the server plugin tells it: "HOTBAR <slot out>
// <kind> <name>|<kind> <name>|...", with nothing for an empty slot. The kinds
// are the plugin's HeldKinds.
struct HotbarItems {
    struct Item {
        std::string kind, name;  // empty for an empty slot
    };
    int active = -1;
    int before = -1;          // the slot that was out before this one
    std::vector<Item> items;  // empty before the plugin has said
    bool known() const { return !items.empty(); }
};

inline bool parse_hotbar(const std::string& line, HotbarItems& out) {
    if (line.rfind("HOTBAR ", 0) != 0) return false;
    const char* at = line.c_str() + 7;
    char* end = nullptr;
    const int active = static_cast<int>(std::strtol(at, &end, 10));
    if (end == at || *end != ' ') return false;
    const std::string rest = end + 1;
    std::vector<HotbarItems::Item> items;
    for (size_t from = 0;;) {
        const size_t bar = rest.find('|', from);
        const std::string item = rest.substr(from, bar == std::string::npos ? bar : bar - from);
        const size_t space = item.find(' ');
        items.push_back(space == std::string::npos ? HotbarItems::Item{item, item}
                                                   : HotbarItems::Item{item.substr(0, space), item.substr(space + 1)});
        if (bar == std::string::npos) break;
        from = bar + 1;
    }
    const int slot = active >= 0 && active < static_cast<int>(items.size()) ? active : -1;
    if (slot != out.active) out.before = out.active;
    out.active = slot;
    out.items = std::move(items);
    return true;
}

// Where things hang. Your main hand is the one that attacks.
enum BodyPlace { kMainShoulder, kOtherShoulder, kMainHip, kOtherHip, kBodyPlaces };
constexpr bool is_shoulder(int place) { return place == kMainShoulder || place == kOtherShoulder; }

constexpr int kPlaceAuto = 0, kPlaceNothing = -1;  // or a hotbar slot, 1 to 9

// The hotbar slot (from 0) that hangs at each place, or -1. Places left on auto
// share out what's in the hotbar, first slot first: something that shoots over your
// other shoulder, a melee weapon at your other side, where your main hand draws it
// from, a tool at your main side, and whatever is left over your main shoulder. Without
// the server plugin nobody says what's in the hotbar, so they're slots 1 to 4.
inline void body_slots(const HotbarItems& hotbar, const int choice[kBodyPlaces], int out[kBodyPlaces]) {
    const int count = static_cast<int>(hotbar.items.size());
    bool used[9] = {};
    for (int place = 0; place < kBodyPlaces; ++place) {
        out[place] = choice[place] > 0 ? choice[place] - 1 : -1;
        if (out[place] >= 0 && out[place] < 9) used[out[place]] = true;
        if (hotbar.known() && (out[place] >= count || (out[place] >= 0 && hotbar.items[out[place]].kind.empty())))
            out[place] = -1;
    }
    const auto first = [&](std::initializer_list<const char*> kinds) {
        for (int slot = 0; slot < std::min(count, 9); ++slot)
            if (!used[slot] &&
                std::any_of(kinds.begin(), kinds.end(), [&](const char* k) { return hotbar.items[slot].kind == k; }))
                return slot;
        return -1;
    };
    const auto fill = [&](int place, std::initializer_list<std::initializer_list<const char*>> wanted) {
        if (choice[place] != kPlaceAuto) return;
        if (!hotbar.known()) {
            out[place] = place;
            return;
        }
        for (const auto& kinds : wanted)
            if (out[place] < 0) out[place] = first(kinds);
        if (out[place] >= 0) used[out[place]] = true;
    };
    // Spears and staffs are too long for a belt.
    const auto melee = {"weapon"}, spears = {"spear"}, shoots = {"bow", "crossbow", "gun"}, magic = {"staff"},
               tools = {"tool", "drill"}, farm = {"farm"};
    fill(kOtherShoulder, {shoots, magic, spears});
    fill(kOtherHip, {melee});
    fill(kMainHip, {tools, farm});
    if (hotbar.known()) fill(kOtherHip, {tools, farm});
    fill(kMainShoulder, {melee, spears, magic, shoots, tools, farm});
}

// The slot a grab at a place takes out: what hangs there, or, with that out
// already, what you held before it, or an empty slot. -1 for nothing.
inline int grab_slot(const HotbarItems& hotbar, int hangs) {
    if (hangs < 0 || !hotbar.known() || hotbar.active != hangs) return hangs;
    if (hotbar.before >= 0 && hotbar.before < std::min<int>(9, static_cast<int>(hotbar.items.size())))
        return hotbar.before;
    for (int slot = 0; slot < std::min<int>(9, static_cast<int>(hotbar.items.size())); ++slot)
        if (hotbar.items[slot].kind.empty()) return slot;
    return -1;
}

// Which way your body faces, by your head: it stays put as you glance around,
// comes along when you turn far, and slowly catches up.
struct BodyFacing {
    static constexpr float kGlance = 0.8f;  // radians, about 45 degrees
    bool have = false;
    float yaw = 0;

    void step(const Mat4& head, float dt) {
        // Looking down, the top of your head points ahead; looking up, it points back.
        const Vec3 forward = transform_direction(head, {0, 0, -1}), up = transform_direction(head, {0, 1, 0});
        const float to = yaw_of(forward - up * forward.y);
        if (!have) yaw = to;
        have = true;
        const float off = MouseFollower::wrap(to - yaw);
        const float kept = std::clamp(off, -kGlance, kGlance) * std::exp(-dt / 1.5f);
        yaw = MouseFollower::wrap(to - kept);
    }
};

// The base of your neck. It turns with your head, so looking down doesn't move it.
inline Vec3 neck_of(const Mat4& head) { return transform_point(head, {0, -0.10f, 0.09f}); }

// A spot from the base of your neck, in your body's axes: x to your right, y up
// and z behind you, in meters.
inline Vec3 on_body(const Mat4& head, float yaw, Vec3 spot) {
    return transform_direction(rotation_y(-yaw), spot - neck_of(head));
}

// The place a hand is at, or -1. margin: how much further out still counts.
// hip_drop: how far your hips are below your eyes.
inline int body_place(Vec3 at, int main_hand, float hip_drop, float margin = 0) {
    const float side = std::fabs(at.x);
    const bool main = (at.x > 0) == (main_hand == 1);
    // Behind your ears, over the shoulder: aiming and guarding stay ahead of it.
    if (side > 0.04f - margin && side < 0.40f + margin && at.y > -0.22f - margin && at.y < 0.25f + margin &&
        at.z > 0.05f - margin && at.z < 0.55f + margin)
        return main ? kMainShoulder : kOtherShoulder;
    const float up = at.y + hip_drop - 0.10f;  // from your hips; the neck is 10 cm under your eyes
    if (side > 0.09f - margin && side < 0.40f + margin && std::fabs(up) < 0.15f + margin && at.z > -0.17f - margin &&
        at.z < 0.27f + margin)
        return main ? kMainHip : kOtherHip;
    return -1;
}

// A grip pressed over a shoulder takes what's there at once: nobody reaches
// back there by accident. At a hip, where hands hang all the time, the grip
// keeps its usual work until you pull your hand away with it held.
struct BodyGrab {
    static constexpr float kPull = 0.12f;      // meters from where the grip was pressed
    static constexpr float kPullTime = 0.8f;   // seconds to do it in
    static constexpr float kCalm = 1.5f;       // meters a second: faster, a hand only passes a shoulder

    struct In {
        bool valid[2] = {};
        Vec3 at[2];           // the hands, from on_body
        float speed[2] = {};  // meters per second
        bool down[2] = {};    // the grip buttons
        bool free[2] = {};    // whether that grip has nothing else to take hold of
        int main_hand = 1;
        float hip_drop = 0.65f;
        int slots[kBodyPlaces] = {-1, -1, -1, -1};  // from body_slots
    };
    struct Out {
        int place = -1;  // taken from here just now
        int hand = -1;   // by this hand
        bool felt[2] = {};  // this hand has just come to a shoulder with something on it
    };

    bool holding[2] = {};  // this grip took something: it does nothing else until it's let go
    int pulling = -1;      // the hip your main hand may be taking something from

    Out step(const In& in, bool can, float dt) {
        Out out;
        for (int hand = 0; hand < 2; ++hand) {
            const bool pressed = in.down[hand] && !was_down_[hand];
            was_down_[hand] = in.down[hand];
            if (!in.down[hand]) holding[hand] = false;
            // A hand behind your head can drop out of the cameras' sight for a moment.
            if (!in.valid[hand] || !can) {
                if (!can) near_[hand] = -1;
                if (hand == in.main_hand) pulling = -1;
                continue;
            }
            int place = body_place(in.at[hand], in.main_hand, in.hip_drop);
            if (place >= 0 && in.slots[place] < 0) place = -1;
            if (near_[hand] >= 0 && body_place(in.at[hand], in.main_hand, in.hip_drop, 0.04f) != near_[hand])
                near_[hand] = -1;
            if (is_shoulder(place) && near_[hand] != place && in.speed[hand] < kCalm) {
                near_[hand] = place;
                out.felt[hand] = true;
            }
            if (pressed && in.free[hand] && is_shoulder(place)) {
                holding[hand] = true;
                out.place = place, out.hand = hand;
            }
            // Items go in your main hand, so the other one hangs at its hip in peace.
            if (hand != in.main_hand) continue;
            if (pressed && in.free[hand] && place >= 0 && !is_shoulder(place)) {
                pulling = place;
                from_ = in.at[hand];
                pulled_for_ = 0;
            } else if (pulling >= 0) {
                pulled_for_ += dt;
                if (!in.down[hand] || !in.free[hand] || pulled_for_ > kPullTime) {
                    pulling = -1;
                } else if (length(in.at[hand] - from_) > kPull) {
                    holding[hand] = true;
                    out.place = pulling, out.hand = hand;
                    pulling = -1;
                }
            }
        }
        return out;
    }

    // The grip is doing something else.
    void leave_be() { pulling = -1; }

private:
    bool was_down_[2] = {};
    int near_[2] = {-1, -1};
    Vec3 from_;
    float pulled_for_ = 0;
};

}  // namespace hvr
