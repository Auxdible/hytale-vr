// Making weapons by hand at the Blacksmith's Anvil: lay a metal bar on it,
// touch the weapon you want of those floating over it, and hammer the bar. The
// server plugin knows the recipes, counts the blows and does the crafting; this
// decides what your hands are doing there. Platform-free.
//
// Places here are in the anvil's own frame, in blocks: the origin where the
// bar lies on it, +y up, +z toward the side you stand on. The forge is along
// the x axis, on the side the plugin says (side: 1 or -1).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "blocky_model.h"
#include "vrmath.h"

namespace hvr {

// "ANVIL id flags" and three times "x y z": where the bar lies from Hytale's
// camera, the anvil's front and its length, in Hytale's axes.
struct AnvilSpot {
    int id = 0;
    bool there = false, metal = false;  // an anvil is near; what you hold is metal for it
    Vec3 at, front{0, 0, 1}, along{1, 0, 0};
};

inline bool parse_anvil(const std::string& line, AnvilSpot& out) {
    AnvilSpot a;
    int flags = 0;
    if (std::sscanf(line.c_str(), "ANVIL %d %d %f %f %f %f %f %f %f %f %f", &a.id, &flags, &a.at.x, &a.at.y, &a.at.z,
                    &a.front.x, &a.front.y, &a.front.z, &a.along.x, &a.along.y, &a.along.z) != 11)
        return false;
    a.there = (flags & 1) != 0 && length(a.front) > 0.5f && length(a.along) > 0.5f;
    a.metal = a.there && (flags & 2) != 0;
    out = a;
    return true;
}

// The anvil's frame, from where its bar lies. Hytale's axes may be mirrored
// from the plugin's, so which side the forge is on comes out as a sign.
inline Mat4 anvil_frame(Vec3 at, Vec3 front, Vec3 along, int& side) {
    const Vec3 up{0, 1, 0}, z = normalize(front), x = cross(up, z);
    side = dot(x, along) < 0 ? -1 : 1;
    const Vec3 columns[4] = {x, up, z, at};
    Mat4 m;
    for (int c = 0; c < 4; ++c) m.at(0, c) = columns[c].x, m.at(1, c) = columns[c].y, m.at(2, c) = columns[c].z;
    return m;
}

struct AnvilChoice {
    std::string item, missing;  // the plugin's descriptions, for drawing; missing may be empty
    int blows = 1;
    bool can = false;
    int lock = 0;               // -1 a recipe you don't have, else the level the bench needs
    int have = 0, need = 0;     // of the first material there's too little of
    // What's written under it, "" for nothing.
    std::string label() const {
        if (can) return "";
        if (lock < 0) return "LOCKED";
        if (lock > 0) return "LEVEL " + std::to_string(lock);
        return need > 0 ? std::to_string(std::clamp(have, 0, 999)) + "/" + std::to_string(std::clamp(need, 0, 999)) : "";
    }
};

class Anvil {
public:
    enum class Stage { Idle, Laying, Choosing, Hammering, Done };

    static constexpr float kFar = 2.4f;         // blocks: further off and you've left it
    static constexpr float kTouch = 0.13f;      // how near a hand touches a weapon
    static constexpr float kStrikeSpeed = 0.8f; // blocks a second, downward: slower is only a tap
    static constexpr float kBarTop = 0.13f;     // the hammer's head meets the bar here
    static constexpr float kDoneFor = 1.4f;     // seconds the finished weapon shows

    struct Hand {
        bool valid = false;
        bool grip = false;    // its grip button is down
        bool free = false;    // and has nothing else to take hold of
        bool metal = false;   // it holds the bar
        bool hammer = false;  // it holds a hammer of your own
        Vec3 palm, tip;       // its middle, and its end for touching things
        Vec3 head;            // where a hammer's head is, or would be
    };
    struct In {
        bool can = false;  // you're playing, and the plugin's there
        Hand hands[2];
        Vec3 eye;
        int side = 1;
        float dt = 0;
    };
    struct Out {
        const char* step = nullptr;  // to tell the plugin
        int choice = 0;
        bool struck[2] = {}, tapped[2] = {};   // the hammer hit the bar, or only touched it
        bool touched[2] = {}, refused[2] = {}; // a hand picked a weapon, or one that can't be made
        bool took[2] = {}, laid = false;       // a hand took the hammer; the bar went down
    };

    Stage stage = Stage::Idle;
    std::string bar, hammer;  // the plugin's descriptions, for drawing
    std::vector<AnvilChoice> choices;
    int picked = -1, near_choice = -1;  // near_choice: the one a hand is close to
    int blows = 0, needed = 1;
    bool holding[2] = {};  // this hand has the anvil's own hammer, while its grip is down
    bool gripped[2] = {};  // and that grip does nothing else until it's let go, even once the hammer's gone
    float done_for = 0;
    float since_blow = 9;

    bool busy() const { return stage == Stage::Choosing || stage == Stage::Hammering || stage == Stage::Done; }
    // The bar you hold is lying on the anvil instead.
    bool bar_down() const { return busy() || stage == Stage::Laying; }
    float progress() const { return stage == Stage::Done ? 1.0f : static_cast<float>(blows) / static_cast<float>(std::max(needed, 1)); }

    // How many go side by side, and where each floats: up to five in a row, over the middle of the anvil.
    static int columns(int count) { return count <= 5 ? std::max(count, 1) : (count + 1) / 2; }
    static Vec3 choice_at(int i, int count, int side) {
        const int across = columns(count), row = i / across;
        const int here = std::min(count - row * across, across);
        const float x = (static_cast<float>(i % across) - 0.5f * static_cast<float>(here - 1)) * 0.32f;
        return {x + 0.4f * static_cast<float>(side), count > across ? (row == 0 ? 0.95f : 0.45f) : 0.6f, 0.08f};
    }
    // The one you picked waits here while you hammer, out of the hammer's way.
    static Vec3 picked_at(int side) { return {0.45f * static_cast<float>(side), 0.5f, 0.0f}; }

    // A WORK line from the plugin. False for anything else.
    bool take(const std::string& line) {
        if (line.rfind("WORK ", 0) != 0) return false;
        const std::string rest = line.substr(5);
        int a = 0, b = 0, used = 0;
        const auto text = [&](int at) { return rest.substr(static_cast<size_t>(at)); };
        if (rest == "none") {
            forget();
        } else if (std::sscanf(rest.c_str(), "lay %d %n", &a, &used) == 1 && used > 0) {
            stage = Stage::Choosing;
            settling_[0] = settling_[1] = true;
            choices.assign(static_cast<size_t>(std::clamp(a, 0, kMost)), AnvilChoice{});
            bar = text(used);
            picked = near_choice = -1;
            blows = 0;
        } else if (rest.rfind("hammer ", 0) == 0) {
            hammer = rest.substr(7);
        } else if (AnvilChoice c; read_item(rest, a, c, used)) {
            if (known(a)) c.missing = choices[static_cast<size_t>(a)].missing, c.item = text(used), choices[static_cast<size_t>(a)] = c;
        } else if (used = 0, std::sscanf(rest.c_str(), "missing %d %n", &a, &used) == 1 && used > 0) {
            if (known(a)) choices[static_cast<size_t>(a)].missing = text(used);
        } else if (std::sscanf(rest.c_str(), "picked %d", &a) == 1) {
            if (stage != Stage::Choosing && stage != Stage::Hammering) return true;
            picked = known(a) ? a : -1;
            blows = 0;
            needed = picked >= 0 ? choices[static_cast<size_t>(picked)].blows : 1;
            stage = picked >= 0 ? Stage::Hammering : Stage::Choosing;
            settling_[0] = settling_[1] = true;
        } else if (std::sscanf(rest.c_str(), "blow %d %d", &a, &b) == 2) {
            if (stage == Stage::Hammering) blows = a, needed = std::max(b, 1);
        } else if (std::sscanf(rest.c_str(), "done %d", &a) == 1) {
            if (stage == Stage::Hammering) stage = Stage::Done, done_for = 0, blows = needed;
        } else if (rest.rfind("failed", 0) == 0) {
            forget();
        }
        return true;
    }

    // Back to nothing on the anvil. The bar in your hand has to leave it before it goes down again.
    void forget() {
        stage = Stage::Idle;
        choices.clear();
        picked = near_choice = -1;
        blows = 0;
        holding[0] = holding[1] = false;
        lifted_ = false;
    }

    Out step(const In& in) {
        Out out;
        since_blow += in.dt;
        for (int h = 0; h < 2; ++h) gripped[h] = gripped[h] && in.hands[h].grip;
        const bool away = !in.can || length(in.eye) > kFar;
        if (away) {
            // A menu open for a moment loses nothing; walking off gives it up.
            if (stage != Stage::Idle && length(in.eye) > kFar) out.step = "stop", forget();
            holding[0] = holding[1] = false;
            for (int h = 0; h < 2; ++h) known_head_[h] = false, was_grip_[h] = in.hands[h].grip;
            lifted_ = true;
            return out;
        }
        lift(in);
        if (stage == Stage::Laying && (waited_ += in.dt) > 1.5f) forget();
        if (stage == Stage::Done && (done_for += in.dt) > kDoneFor) forget();
        near_choice = -1;
        for (int h = 0; h < 2; ++h) hand(in, h, out);
        return out;
    }

    // Whether this hand's swings belong to the anvil now.
    bool claims(int h) const { return holding[h] || own_[h]; }
    // Whether a grip here would take the hammer.
    bool offers_hammer(const Hand& hand) const {
        return stage == Stage::Hammering && hand.valid && !hand.hammer && length(hand.palm - Vec3{0, 0.15f, 0.1f}) < 0.7f;
    }

private:
    static constexpr int kMost = 24;

    bool known(int i) const { return i >= 0 && i < static_cast<int>(choices.size()); }

    // "item <i> <blows> <can> <lock> <have> <need> <json>"
    static bool read_item(const std::string& rest, int& i, AnvilChoice& c, int& used) {
        int can = 0;
        used = 0;
        if (std::sscanf(rest.c_str(), "item %d %d %d %d %d %d %n", &i, &c.blows, &can, &c.lock, &c.have, &c.need, &used) != 6 ||
            used <= 0)
            return false;
        c.can = can != 0;
        c.blows = std::clamp(c.blows, 1, 99);
        return true;
    }

    // The bar's been away from the anvil since the last one was done.
    void lift(const In& in) {
        if (lifted_) return;
        lifted_ = true;
        for (const Hand& h : in.hands)
            if (h.valid && h.metal && length(h.palm) < 0.55f) lifted_ = false;
    }

    static bool over_bar(Vec3 p) { return std::fabs(p.x) < 0.3f && std::fabs(p.z) < 0.35f; }

    void hand(const In& in, int h, Out& out) {
        const Hand& hand = in.hands[h];
        const bool pressed = hand.grip && !was_grip_[h];
        was_grip_[h] = hand.grip;
        own_[h] = busy() && hand.valid && hand.hammer && length(hand.palm) < 1.2f;
        if (!hand.valid || !hand.grip || (stage != Stage::Hammering && stage != Stage::Done)) holding[h] = false;
        if (!hand.valid) {
            known_head_[h] = false;
            return;
        }
        if (stage == Stage::Idle && hand.metal && lifted_ && !out.step && std::fabs(hand.palm.x) < 0.45f &&
            std::fabs(hand.palm.z) < 0.4f && hand.palm.y < 0.22f && hand.palm.y > -0.3f) {
            stage = Stage::Laying;
            waited_ = 0;
            lifted_ = false;
            out.step = "lay";
            out.laid = true;
            return;
        }
        if (stage == Stage::Choosing) choose(in, h, out);
        // The one you picked, touched again before the first blow, brings the others back.
        if (stage == Stage::Hammering && blows == 0 && !claims(h) && !out.step) {
            const bool at = length(hand.tip - picked_at(in.side)) < kTouch;
            if (at && !at_picked_[h]) out.step = "pick", out.choice = -1, out.touched[h] = true;
            at_picked_[h] = at;
        } else {
            at_picked_[h] = true;  // a hand that's there already has to leave first
        }
        if (pressed && hand.free && offers_hammer(hand) && !holding[1 - h] && !own_[1 - h]) {
            holding[h] = gripped[h] = out.took[h] = true;
            known_head_[h] = false;
        }
        strike(in, h, out);
    }

    void choose(const In& in, int h, Out& out) {
        const int count = static_cast<int>(choices.size());
        int best = -1;
        float apart = 0.3f;
        for (int i = 0; i < count; ++i) {
            const float d = length(in.hands[h].tip - choice_at(i, count, in.side));
            if (d < apart) apart = d, best = i;
        }
        if (best >= 0) near_choice = best;
        const int touching = best >= 0 && apart < kTouch ? best : -1;
        // A hand that's already where they come up hasn't touched any.
        if (touching >= 0 && touching != touching_[h] && !settling_[h] && !out.step) {
            if (choices[static_cast<size_t>(touching)].can) out.step = "pick", out.choice = touching, out.touched[h] = true;
            else out.refused[h] = true;
        }
        touching_[h] = touching;
        settling_[h] = false;
    }

    // A blow is the hammer's head coming down onto the bar, fast enough.
    void strike(const In& in, int h, Out& out) {
        const Vec3 head = in.hands[h].head, before = last_head_[h];
        const bool had = known_head_[h];
        last_head_[h] = head;
        known_head_[h] = claims(h);
        if (!had || !known_head_[h] || in.dt <= 0 || stage != Stage::Hammering) return;
        if (before.y <= kBarTop || head.y > kBarTop) return;
        const float through = (before.y - kBarTop) / std::max(before.y - head.y, 1e-4f);
        if (!over_bar(before + (head - before) * through)) return;
        if ((before.y - head.y) / in.dt < kStrikeSpeed) {
            out.tapped[h] = true;
        } else if (since_blow > 0.2f && !out.step) {
            out.step = "blow";
            out.struck[h] = true;
            since_blow = 0;
        }
    }

    bool lifted_ = true;
    bool own_[2] = {}, was_grip_[2] = {}, known_head_[2] = {}, at_picked_[2] = {true, true};
    bool settling_[2] = {true, true};
    int touching_[2] = {-1, -1};
    Vec3 last_head_[2];
    float waited_ = 0;
};

// Stands a mesh up at a place, turned so its broad side faces the front, and no
// bigger than size either way. grown: how much bigger than that it's shown.
inline Mat4 stand_at(const blocky::Bounds& bounds, Vec3 at, float size, float grown = 1) {
    const Vec3 extent = bounds.extent();
    const bool turn = extent.z > extent.x;
    const float most = std::max({extent.x, extent.y, extent.z, 1e-3f});
    const float k = size / most * grown;
    return translation(at) * (turn ? rotation_y(-1.57079633f) : Mat4{}) * scale({k, k, k}) *
           translation(bounds.center() * -1.0f);
}

// Lays a mesh on the anvil, its length toward you, flatter and longer the
// further it's been hammered (0..1). unit: blocks per unit of the mesh.
inline Mat4 lie_on_anvil(const blocky::Bounds& bounds, float unit, float hammered) {
    const Vec3 extent = bounds.extent();
    const bool turn = extent.x > extent.z;
    const float flat = 1 - 0.45f * hammered, longer = 1 + 0.35f * hammered;
    const Vec3 middle = bounds.center();
    return scale({1, flat, longer}) * (turn ? rotation_y(1.57079633f) : Mat4{}) * scale({unit, unit, unit}) *
           translation(Vec3{-middle.x, -bounds.low.y, -middle.z});
}

}  // namespace hvr
