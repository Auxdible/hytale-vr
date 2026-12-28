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
#include "glyphs.h"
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
        for (std::string& line : wrap_name(text.substr(from, to - from), letters)) {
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
    if (thing.count > 1) lines.push_back({"MAKES", std::to_string(thing.count), PanelLine::Dim, ""});
    for (const ShelfPart& part : thing.parts)
        add_parts({AnvilPart{part.name, look(part.key), part.have, part.need}}, lines);
    add_text(thing.why, thing.can ? PanelLine::Dim : PanelLine::Bad, lines);
    return lines;
}

// --- Signs: words on a small board, to touch and squeeze ---

struct ShelfSign {
    int id = 0;
    std::string text;
    Vec3 at;    // its middle
    Mat4 turn;  // +z out of it, toward you
    float wide = 0, high = 0;
    bool on = false;
};

enum class SignLook { Plain, On, Over };
constexpr int kSignRows = kGlyphRows + 6;

inline float sign_width(const std::string& text, float high) {
    return high * static_cast<float>(text_width(text) + 8) / static_cast<float>(kSignRows);
}

struct SignSpot {
    int row = 0;
    float x = 0, wide = 0, high = 0;
};

// Puts signs side by side in rows no wider than most, each row in the middle.
// The first row is 0, the top one.
inline std::vector<SignSpot> sign_rows(const std::vector<std::string>& texts, float high, float most) {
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
        spot.wide = sign_width(text, high), spot.high = high;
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

// A sign's board and its words, one texture pixel a letter's own times four.
inline AmmoPicture draw_sign(const std::string& text, SignLook look) {
    constexpr int kPixel = 4;
    constexpr uint8_t kBoard[3][4] = {{74, 48, 30, 255}, {198, 146, 58, 255}, {128, 86, 52, 255}};
    constexpr uint8_t kRim[3][4] = {{116, 76, 46, 255}, {250, 214, 130, 255}, {238, 206, 150, 255}};
    constexpr uint8_t kInk[3][4] = {{230, 214, 190, 255}, {42, 26, 14, 255}, {255, 255, 255, 255}};
    const int style = static_cast<int>(look), columns = text_width(text) + 8;
    AmmoPicture picture;
    picture.width = columns * kPixel, picture.height = kSignRows * kPixel;
    picture.rgba.resize(static_cast<size_t>(picture.width * picture.height * 4));
    const auto fill = [&](int x, int y, const uint8_t* ink) {
        for (int py = 0; py < kPixel; ++py)
            for (int px = 0; px < kPixel; ++px)
                std::copy_n(ink, 4, &picture.rgba[static_cast<size_t>((((kSignRows - 1 - y) * kPixel + py) * picture.width + x * kPixel + px) * 4)]);
    };
    for (int y = 0; y < kSignRows; ++y)
        for (int x = 0; x < columns; ++x)
            fill(x, y, x == 0 || y == 0 || x == columns - 1 || y == kSignRows - 1 ? kRim[style] : kBoard[style]);
    int left = 4;
    for (const char c : text) {
        const Glyph* g = glyph(c);
        if (!g) continue;
        for (int y = 0; y < kGlyphRows; ++y)
            for (int x = 0; x < g->width; ++x)
                if (g->rows[y] >> (g->width - 1 - x) & 1) fill(left + x, 3 + y, kInk[style]);
        left += g->width + 1;
    }
    return picture;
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
