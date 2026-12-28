// Making weapons by hand at the Blacksmith's Anvil: grip at it for the metals it
// works, or lay a bar from your hand on it; grip the weapon you want of those
// floating over it, and hammer the bar. With this on, Hytale's own menu for the
// anvil never opens, so what only that did is here too: recipes without metal,
// what you're short of, and making the anvil better. The server plugin knows
// the recipes, counts the blows and does the crafting; this decides what your
// hands are doing there. Platform-free.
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

// Something a weapon or a better anvil takes, and how much of it you have.
struct AnvilPart {
    std::string name, item;  // the plugin's description, for drawing
    int have = 0, need = 0;
};

struct AnvilChoice {
    std::string name, item;
    int blows = 1;
    bool can = false;
    int lock = 0;  // -1 a recipe you don't have, else the level the bench needs
    std::vector<AnvilPart> parts;
};

// The anvil itself, for the panel on its left.
struct AnvilBench {
    std::string name;
    int tier = 1, most = 1, chests = 0;
    bool can = false;              // it can be made better now
    std::vector<AnvilPart> parts;  // with these
};

class Anvil {
public:
    enum class Stage { Idle, Metals, Laying, Choosing, Hammering, Done };

    static constexpr float kFar = 5.5f;         // blocks: further off and you've left it
    static constexpr float kNear = 0.3f;        // how near a hand reaches for a weapon
    static constexpr float kButton = 0.14f;     // and for one of the signs you grip
    static constexpr float kStrikeSpeed = 0.6f; // blocks a second, downward: slower is only a tap
    static constexpr float kBarTop = 0.16f;     // the hammer's head meets the bar here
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
        Vec3 eye, look{0, 0, -1};  // your head, and the way it faces
        int side = 1;
        float dt = 0;
    };
    struct Out {
        const char* step = nullptr;  // to tell the plugin
        int choice = 0;
        bool struck[2] = {}, tapped[2] = {};   // the hammer hit the bar, or only touched it
        bool touched[2] = {}, refused[2] = {}; // a hand gripped a weapon or sign, or nothing there or that can't be made
        bool took[2] = {}, laid = false;       // a hand took the hammer; the bar went down
    };

    Stage stage = Stage::Idle;
    std::string bar, hammer;  // the plugin's descriptions, for drawing
    std::vector<AnvilChoice> choices;
    AnvilBench bench;
    int picked = -1, near_choice = -1;  // near_choice: the one a hand is close to
    int looked_at = -1;                 // the last one that was, whose parts are shown
    bool upgrading = false;             // it's the anvil itself you're hammering
    bool near_back = false, near_upgrade = false;  // a hand is at that sign
    int blows = 0, needed = 1;
    bool holding[2] = {};  // this hand has the anvil's own hammer, while its grip is down
    bool gripped[2] = {};  // and that grip does nothing else until it's let go, even once the hammer's gone
    float done_for = 0;
    float since_blow = 9;

    bool busy() const { return stage == Stage::Choosing || stage == Stage::Hammering || stage == Stage::Done; }
    // Metals or weapons float over the anvil, to be touched.
    bool offering() const { return stage == Stage::Metals || stage == Stage::Choosing; }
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
    // The panels either side: the anvil on your left, what it takes on your right.
    static Vec3 panel_at(bool right, int side) {
        return {0.4f * static_cast<float>(side) + (right ? 1.15f : -1.15f), 0.65f, 0.25f};
    }
    // The signs you grip, over the left panel and under it.
    static Vec3 back_at(int side) { return panel_at(false, side) + Vec3{0, 0.45f, 0.05f}; }
    static Vec3 upgrade_at(int side) { return panel_at(false, side) + Vec3{0, -0.45f, 0.05f}; }
    bool offers_back() const { return offering() || (stage == Stage::Hammering && blows == 0); }
    bool offers_upgrade() const { return offering() && bench.can; }

    // A WORK line from the plugin. False for anything else.
    bool take(const std::string& line) {
        if (line.rfind("WORK ", 0) != 0) return false;
        const std::string rest = line.substr(5);
        int a = 0, b = 0, c = 0, d = 0, used = 0;
        const auto is = [&](const char* word) { return rest.rfind(word, 0) == 0; };
        const auto text = [&] { return rest.substr(static_cast<size_t>(used)); };
        if (rest == "none" || is("failed")) {
            forget();
        } else if (is("bench ")) {
            if (std::sscanf(rest.c_str(), "bench %d %d %d %d %n", &a, &b, &c, &d, &used) != 4 || used <= 0) return true;
            bench = {text(), a, b, c, d != 0, {}};
        } else if (std::sscanf(rest.c_str(), "metals %d", &a) == 1) {
            offer(Stage::Metals, a);
            bar.clear();
        } else if (std::sscanf(rest.c_str(), "lay %d %n", &a, &used) == 1 && used > 0) {
            offer(Stage::Choosing, a);
            bar = text() == "{}" ? "" : text();
        } else if (is("hammer ")) {
            hammer = rest.substr(7);
        } else if (std::sscanf(rest.c_str(), "item %d %d %d %d %n", &a, &b, &c, &d, &used) == 4 && used > 0) {
            if (!known(a)) return true;
            AnvilChoice& choice = choices[static_cast<size_t>(a)];
            choice.blows = std::clamp(b, 1, 99), choice.can = c != 0, choice.lock = d, choice.item = text();
        } else if (used = 0, std::sscanf(rest.c_str(), "name %d %n", &a, &used) == 1 && used > 0) {
            if (known(a)) choices[static_cast<size_t>(a)].name = text();
        } else if (used = 0, std::sscanf(rest.c_str(), "part %d %d %d %n", &a, &b, &c, &used) == 3 && used > 0) {
            if (a != -1 && !known(a)) return true;
            const std::string both = text();
            const size_t tab = both.find('\t');
            std::vector<AnvilPart>& parts = a == -1 ? bench.parts : choices[static_cast<size_t>(a)].parts;
            if (parts.size() < 8) parts.push_back({both.substr(0, tab), tab == std::string::npos ? "" : both.substr(tab + 1), b, c});
        } else if (std::sscanf(rest.c_str(), "upgrade %d", &a) == 1) {
            picked = -1;
            upgrading = true;
            begin(a);
            bar = bench.parts.empty() ? "" : bench.parts[0].item;
        } else if (std::sscanf(rest.c_str(), "picked %d", &a) == 1) {
            if (stage != Stage::Choosing && stage != Stage::Hammering) return true;
            picked = known(a) ? a : -1;
            blows = 0;
            if (picked < 0) {
                stage = Stage::Choosing;
                return true;
            }
            const AnvilChoice& choice = choices[static_cast<size_t>(picked)];
            begin(choice.blows);
            // Made without metal, what it's made of lies there.
            if (bar.empty() && !choice.parts.empty()) bar = choice.parts[0].item;
        } else if (std::sscanf(rest.c_str(), "blow %d %d", &a, &b) == 2) {
            if (stage == Stage::Hammering) blows = a, needed = std::max(b, 1);
        } else if (std::sscanf(rest.c_str(), "done %d", &a) == 1) {
            if (stage == Stage::Hammering) stage = Stage::Done, done_for = 0, blows = needed;
        }
        return true;
    }

    // Back to nothing on the anvil. The bar in your hand has to leave it before it goes down again.
    void forget() {
        stage = Stage::Idle;
        choices.clear();
        picked = near_choice = looked_at = -1;
        blows = 0;
        upgrading = near_back = near_upgrade = false;
        opening_ = 0;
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
        opening_ = std::fmax(opening_ - in.dt, 0.0f);
        if (stage == Stage::Laying && (waited_ += in.dt) > 1.5f) forget();
        if (stage == Stage::Done && (done_for += in.dt) > kDoneFor) forget();
        near_choice = -1;
        near_back = near_upgrade = false;
        for (int h = 0; h < 2; ++h) hand(in, h, out);
        if (near_choice >= 0) looked_at = near_choice;
        return out;
    }

    // Whether this hand's swings belong to the anvil now.
    bool claims(int h) const { return holding[h] || own_[h]; }
    // Whether a grip of this hand is meant for the anvil: the hand is at it, or
    // it's the right one, whose grip uses what you look at, and you look at it.
    // more: how far beside the anvil still counts, with things floating around it.
    static bool grips_anvil(const In& in, int h, float more = 0) {
        return in.hands[h].valid &&
               (at_anvil(in.hands[h].palm, in.side) || (h == 1 && looks_at(in.eye, in.look, in.side, more)));
    }
    static bool at_anvil(Vec3 p, int side) {
        const float x = p.x * static_cast<float>(side);
        const Vec3 off{x - std::clamp(x, -0.3f, 1.1f), p.y - std::clamp(p.y, -0.3f, 0.3f), p.z - std::clamp(p.z, -0.5f, 0.3f)};
        return length(off) < 0.45f;
    }
    // The bench with its forge, and a little over it.
    static bool looks_at(Vec3 eye, Vec3 look, int side, float more = 0) {
        const float s = static_cast<float>(side);
        const float from[3] = {eye.x * s, eye.y, eye.z}, way[3] = {look.x * s, look.y, look.z};
        const float low[3] = {-0.4f - more, -1.0f, -0.8f}, high[3] = {2.0f + more, 0.6f + more, 0.45f};
        float enter = 0, leave = kFar + 2;
        for (int i = 0; i < 3; ++i) {
            if (std::fabs(way[i]) < 1e-5f) {
                if (from[i] < low[i] || from[i] > high[i]) return false;
                continue;
            }
            const float a = (low[i] - from[i]) / way[i], b = (high[i] - from[i]) / way[i];
            enter = std::fmax(enter, std::fmin(a, b)), leave = std::fmin(leave, std::fmax(a, b));
        }
        return enter <= leave;
    }
    // What to do next, for the sign at the anvil; "" for nothing.
    const char* hint() const {
        const bool hammer_out = claims(0) || claims(1);
        switch (stage) {
            case Stage::Idle: return "GRIP TO FORGE";
            case Stage::Metals: return "REACH FOR A METAL AND GRIP IT";
            case Stage::Choosing: return "REACH FOR A WEAPON AND GRIP IT";
            case Stage::Hammering: return !hammer_out ? "HOLD GRIP FOR THE HAMMER" : blows > 0 ? "" : "HIT THE BAR";
            default: return "";
        }
    }
    const char* back_sign() const {
        return stage == Stage::Metals ? "GRIP HERE: CLOSE" : stage == Stage::Choosing || upgrading ? "GRIP HERE: METALS" : "GRIP HERE: WEAPONS";
    }

private:
    static constexpr int kMost = 24;

    bool known(int i) const { return i >= 0 && i < static_cast<int>(choices.size()); }

    void offer(Stage next, int count) {
        stage = next;
        choices.assign(static_cast<size_t>(std::clamp(count, 0, kMost)), AnvilChoice{});
        picked = near_choice = looked_at = -1;
        blows = 0;
        upgrading = false;
        opening_ = 0;
    }

    void begin(int count) {
        stage = Stage::Hammering;
        blows = 0;
        needed = std::clamp(count, 1, 99);
        opening_ = 0;
    }

    // The bar's been away from the anvil since the last one was done.
    void lift(const In& in) {
        if (lifted_) return;
        lifted_ = true;
        for (const Hand& h : in.hands)
            if (h.valid && h.metal && length(h.palm) < 0.55f) lifted_ = false;
    }

    static bool over_bar(Vec3 p) { return std::fabs(p.x) < 0.42f && std::fabs(p.z) < 0.45f; }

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
        if ((stage == Stage::Idle || stage == Stage::Metals) && hand.metal && lifted_ && !out.step && std::fabs(hand.palm.x) < 0.45f &&
            std::fabs(hand.palm.z) < 0.4f && hand.palm.y < 0.22f && hand.palm.y > -0.3f) {
            stage = Stage::Laying;
            waited_ = 0;
            lifted_ = false;
            out.step = "lay";
            out.laid = true;
            return;
        }
        const bool grips = pressed && hand.free;
        if (offering()) reach(in, h);
        // Everything here is gripped, never only touched: a hand reaching past
        // one thing for another would pick it. And with something going on at
        // the anvil, a grip there does nothing else.
        if (grips && stage == Stage::Idle && grips_anvil(in, h)) {
            gripped[h] = true;
            ask(h, "open", 0, out);
        } else if (offers_back() && at_sign(hand.tip, back_at(in.side))) {
            near_back = true;
            if (grips) gripped[h] = true, ask(h, "back", 0, out);
        } else if (offers_upgrade() && at_sign(hand.tip, upgrade_at(in.side))) {
            near_upgrade = true;
            if (grips) gripped[h] = true, ask(h, "upgrade", 0, out);
        } else if (grips && offering() && reached_[h] >= 0) {
            gripped[h] = true;
            // A metal you have none of still shows what it would make.
            if (stage == Stage::Metals || choices[static_cast<size_t>(reached_[h])].can) ask(h, "pick", reached_[h], out);
            else out.refused[h] = true;
        } else if (grips && stage != Stage::Idle && grips_anvil(in, h, 0.6f)) {
            gripped[h] = true;
            if (stage != Stage::Hammering) {
                out.refused[h] = true;
            } else if (!own_[h] && !holding[1 - h] && !own_[1 - h]) {
                holding[h] = out.took[h] = true;
                known_head_[h] = false;
            }
        }
        strike(in, h, out);
    }

    static bool at_sign(Vec3 tip, Vec3 at) { return std::fabs(tip.x - at.x) < 0.3f && length(Vec3{0, tip.y - at.y, tip.z - at.z}) < kButton; }

    // One question at a time, till the plugin answers or a moment has passed.
    void ask(int h, const char* step, int choice, Out& out) {
        if (opening_ > 0 || out.step) return;
        out.step = step, out.choice = choice;
        out.touched[h] = true;
        opening_ = 1.0f;
    }

    // Which of those floating there this hand is closest to.
    void reach(const In& in, int h) {
        const int count = static_cast<int>(choices.size());
        reached_[h] = -1;
        float apart = kNear;
        for (int i = 0; i < count; ++i) {
            const float d = length(in.hands[h].tip - choice_at(i, count, in.side));
            if (d < apart) apart = d, reached_[h] = i;
        }
        if (reached_[h] >= 0) near_choice = reached_[h];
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
    bool own_[2] = {}, was_grip_[2] = {}, known_head_[2] = {};
    int reached_[2] = {-1, -1};
    Vec3 last_head_[2];
    float waited_ = 0;
    float opening_ = 0;  // how long the plugin still has to answer a grip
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
