// Making things by hand at Hytale's benches, the Blacksmith's Anvil first of them:
// grip at one for what it works with (metals, blocks, or its tabs), grip what you
// want of the things floating over it, and do the work: hammer it, chop it, shake
// it or stir it. A bench that works by itself, like the furnace, shows what's in it
// and what you have for it instead, to carry in and out. With this on, Hytale's own
// menus for them never open, so what only those did is here too: what you're short
// of, making several at once, and making the bench better. The server plugin knows
// the recipes, counts the strokes and does the crafting; this decides what your
// hands are doing there. Platform-free.
//
// Places here are in the bench's own frame, in blocks: the origin where the
// work lies on it, +y up, +z toward the side you stand on. An anvil's forge is
// along the x axis, on the side the plugin says (side: 1 or -1).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "blocky_model.h"
#include "vrmath.h"

namespace hvr {

// What a bench takes up around where its work lies, along its length (x), toward
// you (z) and down to its foot, and how far along things float over it. These are
// the anvil's, whose forge is on one side.
struct BenchRoom {
    float x0 = -0.4f, x1 = 2.0f, z0 = -0.8f, z1 = 0.45f, tall = 1, shift = 0.4f;
};

// "ANVIL id flags" and three times "x y z": where the work lies from Hytale's
// camera, the bench's front and its length, in Hytale's axes. Then its room and
// what the sign at it says a grip does.
struct AnvilSpot {
    int id = 0;
    bool there = false, metal = false;  // a bench is near; what you hold goes on it
    bool loads = false;                 // it works by itself, like a furnace
    Vec3 at, front{0, 0, 1}, along{1, 0, 0};
    BenchRoom room;
    std::string verb = "FORGE";
};

inline bool parse_anvil(const std::string& line, AnvilSpot& out) {
    AnvilSpot a;
    int flags = 0, used = 0;
    if (std::sscanf(line.c_str(), "ANVIL %d %d %f %f %f %f %f %f %f %f %f%n", &a.id, &flags, &a.at.x, &a.at.y, &a.at.z,
                    &a.front.x, &a.front.y, &a.front.z, &a.along.x, &a.along.y, &a.along.z, &used) != 11)
        return false;
    a.there = (flags & 1) != 0 && length(a.front) > 0.5f && length(a.along) > 0.5f;
    a.metal = a.there && (flags & 2) != 0;
    a.loads = a.there && (flags & 4) != 0;
    const std::string rest = line.substr(static_cast<size_t>(used));
    BenchRoom r;
    used = 0;
    if (std::sscanf(rest.c_str(), " %f %f %f %f %f %f %n", &r.x0, &r.x1, &r.z0, &r.z1, &r.tall, &r.shift, &used) == 6 && used > 0)
        a.room = r, a.verb = rest.substr(static_cast<size_t>(used));
    out = a;
    return true;
}

// The bench's frame, from where its work lies. Hytale's axes may be mirrored
// from the plugin's, so which side the forge is on comes out as a sign.
inline Mat4 anvil_frame(Vec3 at, Vec3 front, Vec3 along, int& side) {
    const Vec3 up{0, 1, 0}, z = normalize(front), x = cross(up, z);
    side = dot(x, along) < 0 ? -1 : 1;
    const Vec3 columns[4] = {x, up, z, at};
    Mat4 m;
    for (int c = 0; c < 4; ++c) m.at(0, c) = columns[c].x, m.at(1, c) = columns[c].y, m.at(2, c) = columns[c].z;
    return m;
}

// Something a weapon or a better bench takes, and how much of it you have.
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

// The bench itself, for the panel on its left.
struct AnvilBench {
    std::string name;
    int tier = 1, most = 1, chests = 0;
    bool can = false;              // it can be made better now
    std::vector<AnvilPart> parts;  // with these
};

// A stack in a bench that works by itself, or one you could put in.
struct BenchGood {
    enum Where { In, Fuel, Out, Yours, YourFuel };
    int key = 0, count = 0;
    std::string name, item;
    std::vector<AnvilPart> makes;  // what comes of it, need: how many
    int each = 1, seconds = 0;     // how many go in for that, and how long it takes
    bool too_good = false;         // the bench's level is too low for it
    Where where() const { return static_cast<Where>(std::clamp(key / 1000, 0, 4)); }
    bool inside() const { return where() < Yours; }
};

class Anvil {
public:
    enum class Stage { Idle, Metals, Laying, Choosing, Hammering, Done, Loading };
    // What the work is; all but Shake and Stir are strokes downward.
    enum class Motion { Hammer, Chop, Shake, Stir };
    enum class Sign { None, Back, Upgrade, Previous, Next, Amount, Light };
    struct SignPost {
        Sign what;
        std::string text;
        std::string key;  // what you press for it; "" for the grip, unsaid
        Vec3 at;
        float wide = 0.3f;  // how far to its sides a hand still grips it
    };
    struct Place {
        int which;  // of the choices or goods
        Vec3 at;
    };

    static constexpr float kFar = 5.5f;         // blocks: further off and you've left it
    static constexpr float kNear = 0.3f;        // how near a hand reaches for a weapon
    static constexpr float kButton = 0.14f;     // and for one of the signs you grip
    static constexpr float kStrikeSpeed = 0.6f; // blocks a second, downward: slower is only a tap
    static constexpr float kBarTop = 0.16f;     // the hammer's head meets the bar here
    static constexpr float kDoneFor = 1.4f;     // seconds the finished weapon shows
    static constexpr float kInside = 0.42f;     // lower than this over a bench is in it
    static constexpr int kPage = 10;            // how many float there at once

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
        bool back = false;  // the button that goes back in menus was just pressed
        bool can = false;  // you're playing, and the plugin's there
        Hand hands[2];
        Vec3 eye, look{0, 0, -1};  // your head, and the way it faces
        int side = 1;
        BenchRoom room;
        bool loads = false;
        float dt = 0;
    };
    struct Out {
        const char* step = nullptr;  // to tell the plugin
        int choice = 0;
        bool struck[2] = {}, tapped[2] = {};   // the hammer hit the bar, or only touched it
        bool touched[2] = {}, refused[2] = {}; // a hand gripped something or a sign, or nothing there or that can't be made
        bool took[2] = {}, laid = false;       // a hand took the tool; what you held went down
    };

    Stage stage = Stage::Idle;
    std::string bar, hammer;  // the plugin's descriptions, for drawing
    std::vector<AnvilChoice> choices;
    AnvilBench bench;
    int picked = -1, near_choice = -1;  // near_choice: the one a hand is close to
    int looked_at = -1;                 // the last one that was, whose parts are shown
    bool upgrading = false;             // it's the bench itself you're hammering
    Sign near_sign = Sign::None;        // a hand is at that one
    Motion motion = Motion::Hammer;
    std::string groups = "METALS", things = "WEAPONS";  // what there is to choose from; no groups: ""
    std::string verb = "FORGE";
    int amount = 1, most = 1;   // how many are made at once, and could be
    int page = 0;
    std::vector<BenchGood> goods;  // at a bench that works by itself
    int fire = 0, done_percent = -1;  // 0 needs no fuel, 1 out, 2 burning; how far along what's in it is
    BenchRoom room;
    int side = 1;
    BenchGood carried[2];          // what each hand is carrying in or out
    bool carrying[2] = {};
    int blows = 0, needed = 1;
    bool holding[2] = {};  // this hand has the bench's own tool, while its grip is down
    bool gripped[2] = {};  // and that grip does nothing else until it's let go, even once the hammer's gone
    float done_for = 0;
    float since_blow = 9;

    bool busy() const { return stage == Stage::Choosing || stage == Stage::Hammering || stage == Stage::Done; }
    // Metals or weapons float over the anvil, to be touched.
    bool offering() const { return stage == Stage::Metals || stage == Stage::Choosing; }
    int pages() const { return std::max(1, (paged() + kPage - 1) / kPage); }
    // The bar you hold is lying on the anvil instead.
    bool bar_down() const { return busy() || stage == Stage::Laying; }
    float progress() const { return stage == Stage::Done ? 1.0f : static_cast<float>(blows) / static_cast<float>(std::max(needed, 1)); }

    // How many go side by side, and where each floats: up to five in a row, over the middle of the anvil.
    static int columns(int count) { return count <= 5 ? std::max(count, 1) : (count + 1) / 2; }
    static Vec3 choice_at(int i, int count, int side, float shift = BenchRoom{}.shift) {
        const int across = columns(count), row = i / across;
        const int here = std::min(count - row * across, across);
        const float x = (static_cast<float>(i % across) - 0.5f * static_cast<float>(here - 1)) * 0.32f;
        return {x + shift * static_cast<float>(side), count > across ? (row == 0 ? 0.95f : 0.45f) : 0.6f, 0.08f};
    }
    // The one you picked waits here while you hammer, out of the hammer's way.
    static Vec3 picked_at(int side) { return {0.45f * static_cast<float>(side), 0.5f, 0.0f}; }
    // The panels either side: the bench on your left, what it takes on your right.
    static Vec3 panel_at(bool right, int side, float shift = BenchRoom{}.shift) {
        return {shift * static_cast<float>(side) + (right ? 1.15f : -1.15f), 0.65f, 0.25f};
    }

    // Everything that floats there on this page, and where. At a furnace, what's
    // in it is low over it, and what you have for it above that.
    std::vector<Place> places() const {
        std::vector<Place> out;
        const float middle = room.shift * static_cast<float>(side);
        if (offering()) {
            const int first = page * kPage, count = std::min(static_cast<int>(choices.size()) - first, kPage);
            for (int i = 0; i < count; ++i) out.push_back({first + i, choice_at(i, count, side, room.shift)});
        } else if (stage == Stage::Loading) {
            int in = 0, i = 0, yours = 0;
            for (const BenchGood& good : goods) in += good.inside() ? 1 : 0;
            const int first = page * kPage, count = std::min(paged() - first, kPage), across = columns(count);
            const float apart = in > 1 ? std::fmin(0.28f, 1.4f / static_cast<float>(in - 1)) : 0;
            for (int g = 0; g < static_cast<int>(goods.size()); ++g) {
                if (goods[static_cast<size_t>(g)].inside()) {
                    out.push_back({g, {middle + (static_cast<float>(i++) - 0.5f * static_cast<float>(in - 1)) * apart, 0.24f, 0.1f}});
                    continue;
                }
                const int on = yours++ - first;
                if (on < 0 || on >= count) continue;
                const int row = on / across, here = std::min(count - row * across, across);
                const float x = (static_cast<float>(on % across) - 0.5f * static_cast<float>(here - 1)) * 0.3f;
                out.push_back({g, {middle + x, count <= across ? 0.75f : row == 0 ? 0.98f : 0.68f, 0.08f}});
            }
        }
        return out;
    }

    // The signs you grip: under the left panel, and along the bench's front.
    std::vector<SignPost> signs() const {
        std::vector<SignPost> out;
        const Vec3 panel = panel_at(false, side, room.shift);
        const Vec3 front{room.shift * static_cast<float>(side), -0.02f, 0.42f};
        const bool floating = offering() || stage == Stage::Loading;
        // Low, where your hands already are, with what goes with the panel under it.
        const Vec3 under = panel + Vec3{0, -0.45f, 0.05f}, below = panel + Vec3{0, -0.62f, 0.05f};
        if (floating || (stage == Stage::Hammering && blows == 0)) {
            const bool closes = stage == Stage::Metals || stage == Stage::Loading ||
                                ((stage == Stage::Choosing || upgrading) && groups.empty());
            out.push_back({Sign::Back, closes ? "CLOSE" : "BACK TO " + (stage == Stage::Choosing || upgrading ? groups : things), "B", under});
        }
        if (floating && bench.can) out.push_back({Sign::Upgrade, "UPGRADE", "GRIP", below});
        if (stage == Stage::Hammering && blows == 0 && !upgrading && most > 1)
            out.push_back({Sign::Amount, "MAKE " + std::to_string(amount), "GRIP", below});
        if (floating && pages() > 1) {
            out.push_back({Sign::Previous, "PREVIOUS", "", front + Vec3{-0.5f, 0, 0}, 0.2f});
            out.push_back({Sign::Next, "NEXT " + std::to_string(page + 1) + "/" + std::to_string(pages()), "", front + Vec3{0.5f, 0, 0}, 0.2f});
        }
        if (stage == Stage::Loading && fire > 0) out.push_back({Sign::Light, fire == 2 ? "PUT OUT" : "LIGHT", "GRIP", front, 0.25f});
        return out;
    }

    // A WORK line from the plugin. False for anything else.
    bool take(const std::string& line) {
        if (line.rfind("WORK ", 0) != 0) return false;
        const std::string rest = line.substr(5);
        int a = 0, b = 0, c = 0, d = 0, used = 0;
        const auto is = [&](const char* word) { return rest.rfind(word, 0) == 0; };
        const auto text = [&] { return rest.substr(static_cast<size_t>(used)); };
        const auto look = [&] { return look_of(text()); };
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
            bar = look() == "{}" ? "" : look();
        } else if (std::sscanf(rest.c_str(), "look %d %n", &a, &used) == 1 && used > 0) {
            // Said once, and "@n" stands for it in the lines after that.
            if (a == 0) looks_.clear();
            if (a >= 0 && a < 2000) looks_[a] = text();
        } else if (is("way ")) {
            char way[16] = {}, sorts[24] = {}, made[24] = {};
            if (std::sscanf(rest.c_str(), "way %15s %23s %23s", way, sorts, made) != 3) return true;
            const std::string word = way;
            motion = word == "chop" ? Motion::Chop : word == "shake" ? Motion::Shake : word == "stir" ? Motion::Stir : Motion::Hammer;
            groups = std::string(sorts) == "-" ? "" : sorts;
            things = made;
        } else if (std::sscanf(rest.c_str(), "amount %d %d", &a, &b) == 2) {
            amount = std::max(a, 1), most = std::max(b, 1);
        } else if (std::sscanf(rest.c_str(), "load %d %d", &a, &b) == 2) {
            coming_.clear();
            coming_fire_ = a, coming_percent_ = b;
        } else if (rest == "loaded") {
            if (stage != Stage::Loading) offer(Stage::Loading, 0);
            goods = std::move(coming_);
            coming_.clear();
            fire = coming_fire_, done_percent = coming_percent_;
            page = std::min(page, pages() - 1);
            if (looked_at >= static_cast<int>(goods.size())) looked_at = -1;
        } else if (used = 0, std::sscanf(rest.c_str(), "good %d %d %n", &a, &b, &used) == 2 && used > 0) {
            const auto [name, item] = halves(text());
            if (coming_.size() < 200) coming_.push_back({a, b, name, item, {}, 1, 0, false});
        } else if (used = 0, std::sscanf(rest.c_str(), "makes %d %d %d %d %n", &a, &b, &c, &d, &used) == 4 && used > 0) {
            const auto [name, item] = halves(text());
            for (BenchGood& good : coming_)
                if (good.key == a) good.each = b, good.seconds = d, good.makes.push_back({name, item, 0, c});
        } else if (std::sscanf(rest.c_str(), "short %d", &a) == 1) {
            for (BenchGood& good : coming_)
                if (good.key == a) good.too_good = true;
        } else if (is("hammer ")) {
            hammer = look_of(rest.substr(7));
        } else if (std::sscanf(rest.c_str(), "item %d %d %d %d %n", &a, &b, &c, &d, &used) == 4 && used > 0) {
            if (!known(a)) return true;
            AnvilChoice& choice = choices[static_cast<size_t>(a)];
            choice.blows = std::clamp(b, 1, 99), choice.can = c != 0, choice.lock = d, choice.item = look();
        } else if (used = 0, std::sscanf(rest.c_str(), "name %d %n", &a, &used) == 1 && used > 0) {
            if (known(a)) choices[static_cast<size_t>(a)].name = text();
        } else if (used = 0, std::sscanf(rest.c_str(), "part %d %d %d %n", &a, &b, &c, &used) == 3 && used > 0) {
            if (a != -1 && !known(a)) return true;
            const auto [name, item] = halves(text());
            std::vector<AnvilPart>& parts = a == -1 ? bench.parts : choices[static_cast<size_t>(a)].parts;
            if (parts.size() < 8) parts.push_back({name, item, b, c});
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
            // With nothing laid down, what it's made of lies there.
            if (bar.empty() && !choice.parts.empty()) bar = choice.parts[0].item;
        } else if (std::sscanf(rest.c_str(), "blow %d %d", &a, &b) == 2) {
            if (stage == Stage::Hammering) blows = a, needed = std::max(b, 1);
        } else if (std::sscanf(rest.c_str(), "done %d", &a) == 1) {
            if (stage == Stage::Hammering) stage = Stage::Done, done_for = 0, blows = needed;
        }
        return true;
    }

    // Back to nothing on the bench. The bar in your hand has to leave it before it goes down again.
    void forget() {
        stage = Stage::Idle;
        choices.clear();
        picked = near_choice = looked_at = -1;
        blows = 0;
        upgrading = again_ = false;
        near_sign = Sign::None;
        page = 0;
        opening_ = 0;
        goods.clear();
        holding[0] = holding[1] = carrying[0] = carrying[1] = false;
        lifted_ = false;
    }

    Out step(const In& in) {
        Out out;
        since_blow += in.dt;
        room = in.room, side = in.side;
        for (int h = 0; h < 2; ++h) gripped[h] = gripped[h] && in.hands[h].grip;
        const bool away = !in.can || length(in.eye) > kFar;
        if (away) {
            // A menu open for a moment loses nothing; walking off gives it up.
            if (stage != Stage::Idle && length(in.eye) > kFar) out.step = "stop", forget();
            holding[0] = holding[1] = carrying[0] = carrying[1] = false;
            for (int h = 0; h < 2; ++h) known_head_[h] = false, was_grip_[h] = in.hands[h].grip;
            lifted_ = true;
            return out;
        }
        lift(in);
        opening_ = std::fmax(opening_ - in.dt, 0.0f);
        if (stage == Stage::Laying && (waited_ += in.dt) > 1.5f) forget();
        if (stage != Stage::Laying) again_ = false;
        if (stage == Stage::Done && (done_for += in.dt) > kDoneFor) {
            // On to the next one, with the tool still in your hand if you hold it.
            stage = Stage::Laying;
            waited_ = 0;
            again_ = true;
            out.step = "again";
        }
        near_choice = -1;
        near_sign = Sign::None;
        for (int h = 0; h < 2; ++h) hand(in, h, out);
        if (in.back && !out.step && can_go_back()) press(1, Sign::Back, out);
        if (near_choice >= 0) looked_at = near_choice;
        return out;
    }

    // Whether this hand's swings belong to the bench now.
    bool claims(int h) const { return holding[h] || own_[h] || carrying[h]; }
    // Whether a grip of this hand is meant for the anvil: the hand is at it, or
    // it's the right one, whose grip uses what you look at, and you look at it.
    // more: how far beside the bench still counts, with things floating around it.
    static bool grips_anvil(const In& in, int h, float more = 0) {
        return in.hands[h].valid &&
               (at_anvil(in.hands[h].palm, in.side, in.room) || (h == 1 && looks_at(in.eye, in.look, in.side, more, in.room)));
    }
    static bool at_anvil(Vec3 p, int side, const BenchRoom& room = {}) {
        const float x = p.x * static_cast<float>(side);
        const Vec3 off{x - std::clamp(x, room.x0, room.x1), p.y - std::clamp(p.y, -0.3f, 0.3f), p.z - std::clamp(p.z, room.z0, std::fmax(room.z1, 0.0f))};
        return length(off) < 0.45f;
    }
    // All of the bench, and a little over it.
    static bool looks_at(Vec3 eye, Vec3 look, int side, float more = 0, const BenchRoom& room = {}) {
        const float s = static_cast<float>(side);
        const float from[3] = {eye.x * s, eye.y, eye.z}, way[3] = {look.x * s, look.y, look.z};
        const float low[3] = {room.x0 - more, -room.tall, room.z0},
                    high[3] = {room.x1 + more, 0.6f + more, std::fmax(room.z1, 0.1f)};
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
    // Whether the button that goes back in menus goes back here.
    bool can_go_back() const {
        for (const SignPost& sign : signs())
            if (sign.what == Sign::Back) return true;
        return false;
    }
    // What to do next, for the sign at the bench; "" for nothing.
    std::string hint() const {
        const auto lower = [](std::string words) {
            for (char& c : words)
                if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            return words;
        };
        const bool out = claims(0) || claims(1);
        const auto work = [&](const char* take, const char* use) { return std::string(!out ? take : blows > 0 ? "" : use); };
        switch (stage) {
            case Stage::Idle: return "Grip to " + lower(verb);
            case Stage::Metals: return choices.empty() ? "You have no " + lower(groups) + " for this" : "Reach for one and grip it";
            case Stage::Choosing: return "Reach for one and grip it";
            case Stage::Hammering:
                switch (motion) {
                    case Motion::Chop: return work("Hold grip for the knife", "Chop it");
                    case Motion::Shake: return work("Hold grip for the bottle", "Shake it");
                    case Motion::Stir: return work("Hold grip to stir", "Stir in circles");
                    default: return work("Hold grip for the hammer", "Hit it");
                }
            case Stage::Loading:
                for (int h = 0; h < 2; ++h)
                    if (carrying[h]) return carried[h].inside() ? "Lift it out and let go" : "Lower it in and let go";
                return goods.empty() ? "You have nothing for this" : "Grip one to move it in or out";
            default: return "";
        }
    }

private:
    static constexpr int kMost = 400;

    bool known(int i) const { return i >= 0 && i < static_cast<int>(choices.size()); }

    // How many of what floats there are spread over pages.
    int paged() const {
        if (stage != Stage::Loading) return static_cast<int>(choices.size());
        int yours = 0;
        for (const BenchGood& good : goods) yours += good.inside() ? 0 : 1;
        return yours;
    }

    std::string look_of(const std::string& said) const {
        if (said.empty() || said[0] != '@') return said;
        const auto it = looks_.find(std::atoi(said.c_str() + 1));
        return it == looks_.end() ? "" : it->second;
    }

    // A name, and after a tab the item to draw for it.
    std::pair<std::string, std::string> halves(const std::string& both) const {
        const size_t tab = both.find('\t');
        return {both.substr(0, tab), tab == std::string::npos ? "" : look_of(both.substr(tab + 1))};
    }

    // Lower over the bench than its things float, or in it.
    bool in_bench(Vec3 p) const {
        const float x = p.x * static_cast<float>(side);
        return x > room.x0 - 0.15f && x < room.x1 + 0.15f && p.z > room.z0 - 0.2f && p.z < std::fmax(room.z1, 0.0f) + 0.35f &&
               p.y > -room.tall && p.y < kInside;
    }

    void offer(Stage next, int count) {
        stage = next;
        choices.assign(static_cast<size_t>(std::clamp(count, 0, kMost)), AnvilChoice{});
        picked = near_choice = looked_at = -1;
        blows = 0;
        page = 0;
        amount = most = 1;
        upgrading = false;
        opening_ = 0;
        carrying[0] = carrying[1] = false;
    }

    void begin(int count) {
        stage = Stage::Hammering;
        blows = 0;
        needed = std::clamp(count, 1, 99);
        opening_ = 0;
    }

    // What you hold has been away from the bench since the last time it went down.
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
        own_[h] = busy() && motion == Motion::Hammer && hand.valid && hand.hammer && length(hand.palm) < 1.2f;
        if (!hand.valid || !hand.grip || (stage != Stage::Hammering && stage != Stage::Done && !again_)) holding[h] = false;
        if (!hand.valid) {
            carrying[h] = false;
            known_head_[h] = false;
            return;
        }
        if (carrying[h]) {
            if (hand.grip) return;
            // In is in, and out is out; anywhere else it goes back where it was.
            carrying[h] = false;
            const bool in_it = in_bench(hand.tip);
            if (in_it != carried[h].inside() && !out.step) out.step = in_it ? "put" : "take", out.choice = carried[h].key, out.touched[h] = true;
            return;
        }
        // A furnace takes nothing from your hand before you've begun there: you may only be walking by.
        const bool lays = in.loads ? stage == Stage::Loading : stage == Stage::Idle || stage == Stage::Metals;
        if (lays && hand.metal && lifted_ && !out.step && std::fabs(hand.palm.x) < 0.45f &&
            std::fabs(hand.palm.z) < 0.4f && hand.palm.y < (in.loads ? 0.1f : 0.22f) && hand.palm.y > -0.3f) {
            if (!in.loads) stage = Stage::Laying;
            waited_ = 0;
            lifted_ = false;
            out.step = "lay";
            out.laid = true;
            return;
        }
        const bool grips = pressed && hand.free;
        if (offering() || stage == Stage::Loading) reach(in, h);
        const Sign sign = stage == Stage::Idle ? Sign::None : sign_at(hand.tip);
        if (sign != Sign::None) near_sign = sign;
        // Everything here is gripped, never only touched: a hand reaching past
        // one thing for another would pick it. And with something going on at
        // the anvil, a grip there does nothing else.
        if (grips && stage == Stage::Idle && grips_anvil(in, h)) {
            gripped[h] = true;
            ask(h, "open", 0, out);
        } else if (sign != Sign::None) {
            if (grips) gripped[h] = true, press(h, sign, out);
        } else if (grips && stage == Stage::Loading && reached_[h] >= 0) {
            gripped[h] = carrying[h] = out.touched[h] = true;
            carried[h] = goods[static_cast<size_t>(reached_[h])];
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

    Sign sign_at(Vec3 tip) const {
        for (const SignPost& sign : signs())
            if (std::fabs(tip.x - sign.at.x) < sign.wide && length(Vec3{0, tip.y - sign.at.y, tip.z - sign.at.z}) < kButton) return sign.what;
        return Sign::None;
    }

    void press(int h, Sign sign, Out& out) {
        switch (sign) {
            case Sign::Back: return ask(h, "back", 0, out);
            case Sign::Upgrade: return ask(h, "upgrade", 0, out);
            case Sign::Amount: return ask(h, "amount", 0, out);
            case Sign::Light: return ask(h, "light", 0, out);
            case Sign::Next: page = (page + 1) % pages(); break;
            case Sign::Previous: page = (page + pages() - 1) % pages(); break;
            default: return;
        }
        looked_at = -1;
        out.touched[h] = true;
    }

    // One question at a time, till the plugin answers or a moment has passed.
    void ask(int h, const char* step, int choice, Out& out) {
        if (opening_ > 0 || out.step) return;
        out.step = step, out.choice = choice;
        out.touched[h] = true;
        opening_ = 1.0f;
    }

    // Which of those floating there this hand is closest to.
    void reach(const In& in, int h) {
        reached_[h] = -1;
        float apart = kNear;
        for (const Place& place : places()) {
            const float d = length(in.hands[h].tip - place.at);
            if (d < apart) apart = d, reached_[h] = place.which;
        }
        if (reached_[h] >= 0) near_choice = reached_[h];
    }

    // A stroke of the work: the hammer's or knife's head coming down onto it fast
    // enough, the bottle shaken up and down once, or half a circle stirred.
    void strike(const In& in, int h, Out& out) {
        const Vec3 head = in.hands[h].head, before = last_head_[h];
        const bool had = known_head_[h];
        last_head_[h] = head;
        known_head_[h] = claims(h);
        if (!had || !known_head_[h] || in.dt <= 0 || stage != Stage::Hammering) {
            shaken_[h] = 0, stirred_[h] = 0, way_[h] = {};
            return;
        }
        if (motion == Motion::Shake || motion == Motion::Stir) {
            const Vec3 moved = head - before;
            if (motion == Motion::Shake ? shook(h, moved, in.dt) : stir(h, moved, in.dt)) stroke(h, out);
            return;
        }
        if (before.y <= kBarTop || head.y > kBarTop) return;
        const float through = (before.y - kBarTop) / std::max(before.y - head.y, 1e-4f);
        if (!over_bar(before + (head - before) * through)) return;
        if ((before.y - head.y) / in.dt < kStrikeSpeed) {
            out.tapped[h] = true;
        } else {
            stroke(h, out);
        }
    }

    void stroke(int h, Out& out) {
        if (since_blow <= 0.2f || out.step) return;
        out.step = "blow";
        out.struck[h] = true;
        since_blow = 0;
    }

    // Turning back twice, at some speed each way, is once up and down.
    bool shook(int h, Vec3 moved, float dt) {
        if (length(moved) / dt < 0.7f) return false;
        const Vec3 way = normalize(moved);
        const bool turned = length(way_[h]) > 0.5f && dot(way, way_[h]) < -0.3f;
        if (turned || length(way_[h]) < 0.5f) way_[h] = way;
        return turned && ++shaken_[h] % 2 == 0;
    }

    // Half a turn of the way it moves, either way round, seen from above.
    bool stir(int h, Vec3 moved, float dt) {
        const Vec3 flat{moved.x, 0, moved.z};
        if (length(flat) / dt < 0.2f) return false;
        const Vec3 way = normalize(flat), last = way_[h];
        way_[h] = way;
        if (length(last) < 0.5f) return false;
        stirred_[h] += std::atan2(last.x * way.z - last.z * way.x, dot(last, way));
        if (std::fabs(stirred_[h]) < 3.14159265f) return false;
        stirred_[h] = 0;
        return true;
    }

    bool lifted_ = true;
    bool own_[2] = {}, was_grip_[2] = {}, known_head_[2] = {};
    bool again_ = false;  // asked for the next one after the last was done
    std::map<int, std::string> looks_;
    std::vector<BenchGood> coming_;  // the plugin's list, till all of it is here
    int coming_fire_ = 0, coming_percent_ = -1;
    int shaken_[2] = {};
    float stirred_[2] = {};
    Vec3 way_[2];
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
