// A shelf of things to choose from by hand, as the backpack shows recipes,
// memories and Hytale's Creative library, with tabs over it and pages. The
// server plugin fills it, a line at a time; this holds what's on it, says what
// the panel beside it reads, and lays out and draws the signs your hands
// press. Platform-free.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "ammo_label.h"
#include "anvil.h"
#include "anvil_panel.h"
#include "ui_skin.h"
#include "vrmath.h"

namespace hvr {

struct ShelfPart {
    int key = 0, have = 0, need = 0;
    std::string name;
};

struct ShelfThing {
    int key = 0;    // the number of its look, 0 for one that isn't shown
    int count = 1;  // how many you'd get
    bool can = true;
    std::string name, why;  // why: more to read about it, its lines apart by tabs
    std::vector<ShelfPart> parts;
};

struct Shelf {
    int which = 0;  // what's on it, by the plugin's number; 0 nothing
    int tab = 0, page = 0, pages = 1;
    std::vector<std::string> tabs;
    std::vector<ShelfThing> things;
    std::string note;  // what the panel reads while your hands are at nothing, its lines apart by tabs

    // A line from the plugin, without the word it starts with. False for
    // anything that isn't about the shelf. "shelf" begins a new one and "shown"
    // ends it; the others also come by themselves when something changed.
    bool take(const char* rest) {
        int v[6] = {}, used = 0;
        if (std::sscanf(rest, "shelf %d %d %d %d %d %d", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) == 6) {
            *this = Shelf{};
            which = v[0], tab = v[1], page = v[3], pages = std::max(v[4], 1);
            tabs.resize(static_cast<size_t>(std::clamp(v[2], 0, 64)));
            things.resize(static_cast<size_t>(std::clamp(v[5], 0, 120)));
        } else if (std::sscanf(rest, "tab %d %n", &v[0], &used) == 1 && used > 0) {
            if (v[0] >= 0 && v[0] < static_cast<int>(tabs.size())) tabs[static_cast<size_t>(v[0])] = rest + used;
        } else if (std::sscanf(rest, "thing %d %d %d %d %n", &v[0], &v[1], &v[2], &v[3], &used) == 4 && used > 0) {
            if (ShelfThing* t = thing(v[0])) t->key = v[1], t->count = v[2], t->can = v[3] != 0, t->name = rest + used;
        } else if (std::sscanf(rest, "part %d %d %d %d %d %n", &v[0], &v[1], &v[2], &v[3], &v[4], &used) == 5 && used > 0) {
            ShelfThing* t = thing(v[0]);
            if (!t || v[1] < 0 || v[1] > 15) return true;
            if (t->parts.size() <= static_cast<size_t>(v[1])) t->parts.resize(static_cast<size_t>(v[1]) + 1);
            t->parts[static_cast<size_t>(v[1])] = {v[2], v[3], v[4], rest + used};
        } else if (std::sscanf(rest, "why %d %n", &v[0], &used) == 1 && used > 0) {
            if (ShelfThing* t = thing(v[0])) t->why = rest + used;
        } else if (std::string(rest).rfind("note ", 0) == 0) {
            note = rest + 5;
        } else {
            return std::string(rest) == "shown";
        }
        return true;
    }

    ShelfThing* thing(int i) { return i >= 0 && i < static_cast<int>(things.size()) ? &things[static_cast<size_t>(i)] : nullptr; }
    const ShelfThing* thing(int i) const { return const_cast<Shelf*>(this)->thing(i); }
};

// Text whose lines are apart by tabs, in lines that fit a panel.
inline void add_text(const std::string& text, PanelLine::Ink ink, std::vector<PanelLine>& lines, size_t letters = 30, size_t most = 12) {
    for (size_t from = 0; from <= text.size();) {
        const size_t to = std::min(text.find('\t', from), text.size());
        const std::string one = text.substr(from, to - from);
        for (std::string& line : wrap_name(ink == PanelLine::Title ? upper_case(one) : one, letters)) {
            if (lines.size() >= most) return;
            lines.push_back({std::move(line), "", ink, ""});
        }
        from = to + 1;
    }
}

// What the panel says of a thing: what it's made of, with how many you have
// of each. look gives a part's description for its number, for drawing it.
template <class Look>
std::vector<PanelLine> thing_lines(const ShelfThing& thing, const Look& look) {
    std::vector<PanelLine> lines;
    add_text(thing.name, PanelLine::Title, lines, 24);
    if (thing.count > 1) lines.push_back({"Makes", std::to_string(thing.count), PanelLine::Dim, ""});
    for (const ShelfPart& part : thing.parts)
        add_parts({AnvilPart{part.name, look(part.key), part.have, part.need}}, lines);
    add_text(thing.why, thing.can ? PanelLine::Dim : PanelLine::Bad, lines);
    return lines;
}

// --- Signs: words on a small board, to touch and squeeze ---

struct ShelfSign {
    int id = 0;
    std::string text;
    std::string key;  // the controller's button that does the same, if one does
    Vec3 at;    // its middle
    Mat4 turn;  // +z out of it, toward you
    float wide = 0, high = 0;
    bool on = false;
};

enum class SignLook { Plain, On, Over };

// As wide as its words, in the proportions of Hytale's buttons. key: see draw_sign.
constexpr float kSignHigh = 44, kSignText = 25, kSignPad = 16, kSignKeyText = 17;
inline float sign_key_width(const std::string& key) {
    return key.empty() ? 0 : std::max(32.0f, ui::text_width(key, ui::Font::Bold, kSignKeyText) + 18);
}
inline float sign_units(const std::string& text, const std::string& key) {
    return ui::text_width(upper_case(text), ui::Font::Bold, kSignText) + 2 * kSignPad + (key.empty() ? 0 : sign_key_width(key) + 4);
}
inline float sign_width(const std::string& text, float high, const std::string& key = "") { return high * sign_units(text, key) / kSignHigh; }

struct SignSpot {
    int row = 0;
    float x = 0, wide = 0, high = 0;
};

// Puts signs side by side in rows no wider than most, each row in the middle.
// The first row is 0, the top one.
// last_key: a controller's button shown on the last one.
inline std::vector<SignSpot> sign_rows(const std::vector<std::string>& texts, float high, float most, const std::string& last_key = "") {
    const float gap = 0.25f * high;
    std::vector<SignSpot> spots;
    size_t first = 0;
    float x = 0;
    const auto center = [&](size_t end) {
        for (size_t i = first; i < end; ++i) spots[i].x -= 0.5f * (x - gap);
        first = end, x = 0;
    };
    int row = 0;
    for (const std::string& text : texts) {
        SignSpot spot;
        spot.wide = sign_width(text, high, spots.size() + 1 == texts.size() ? last_key : ""), spot.high = high;
        if (spot.wide > most) spot.high *= most / spot.wide, spot.wide = most;
        if (x > 0 && x + spot.wide > most + 1e-4f) center(spots.size()), ++row;
        spot.row = row, spot.x = x + 0.5f * spot.wide;
        x += spot.wide + gap;
        spots.push_back(spot);
    }
    center(spots.size());
    return spots;
}

// The sign a fingertip is at, or -1.
inline int sign_at(const std::vector<ShelfSign>& signs, Vec3 tip, float size = 1) {
    int best = -1;
    float least = 1;
    for (size_t i = 0; i < signs.size(); ++i) {
        const Vec3 off = tip - signs[i].at;
        const auto along = [&](Vec3 way) { return std::fabs(dot(off, transform_direction(signs[i].turn, way))); };
        const float x = along({1, 0, 0}) - 0.5f * signs[i].wide, y = along({0, 1, 0}), z = along({0, 0, 1});
        if (x > 0.008f * size || y > 0.5f * signs[i].high + 0.004f * size || z > 0.04f * size) continue;
        const float d = std::max(x, 0.0f) + y;
        if (d < least) least = d, best = static_cast<int>(i);
    }
    return best;
}

// One of Hytale's buttons. key: what to press on the controller, in the gold
// frame Hytale puts a key in beside "Back".
inline AmmoPicture draw_sign(const std::string& text, SignLook look, const std::string& key = "") {
    const float wide = sign_units(text, key), high = kSignHigh;
    ui::Canvas canvas(wide, high, 2);
    // The gold one is see-through in Hytale, over its panel.
    if (look == SignLook::On) canvas.fill(1, 1, wide - 2, high - 2, ui::kPanel, 4);
    const char* names[3] = {"Common/Buttons/Secondary", "Common/Buttons/Tertiary_Active", "Common/Buttons/Primary_Hovered"};
    const ui::Color inside[3] = {ui::kButton, {104, 97, 77}, ui::kPrimary}, edge[3] = {ui::kButtonEdge, ui::kGold, ui::kPrimaryEdge};
    const ui::Color ink[3] = {ui::kButtonText, ui::kGoldText, ui::kWhite};
    const int style = static_cast<int>(look);
    if (!canvas.patch(names[style], 0, 0, wide, high, 12, 12)) canvas.frame(0, 0, wide, high, inside[style], edge[style], 3, 5);
    float left = kSignPad;
    if (!key.empty()) {
        const float cap = sign_key_width(key), at = 9;
        if (!canvas.patch(look == SignLook::Over ? "Common/BackButtonHovered" : "Common/BackButton", at, 8.5f, cap, 27, 8, 8))
            canvas.frame(at, 8.5f, cap, 27, ui::kPanel, ui::kBronze, 2.5f, 4);
        canvas.text(key, at + 0.5f * (cap - ui::text_width(key, ui::Font::Bold, kSignKeyText)), 22, ui::Font::Bold, kSignKeyText, ui::kText);
        left = at + cap + 11;
    }
    canvas.text(upper_case(text), left, 0.5f * high, ui::Font::Bold, kSignText, ink[style]);
    return canvas.label();
}

// A button that does its thing once, and again and again while it's held.
struct HoldRepeat {
    static constexpr float kWait = 0.5f, kEvery = 0.16f;
    bool step(bool pressed, bool down, float dt) {
        if (pressed) return left_ = kWait, going_ = true;
        if (!down) going_ = false;
        if (!going_ || (left_ -= dt) > 0) return false;
        left_ = kEvery;
        return true;
    }
    void stop() { going_ = false; }

private:
    float left_ = 0;
    bool going_ = false;
};

}  // namespace hvr
