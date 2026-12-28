// The panels beside the Blacksmith's Anvil: the anvil and what would make it
// better on your left, what a weapon takes on your right, as on Hytale's own
// screen for it. Platform-free.
#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "ammo_label.h"
#include "anvil.h"
#include "glyphs.h"

namespace hvr {

struct PanelLine {
    enum Ink : uint8_t { Plain, Title, Dim, Good, Bad };
    std::string text, count;  // count stands at the right edge
    Ink ink = Plain;
    std::string item;         // drawn before the text, the plugin's description
};

inline std::string upper_case(std::string text) {
    for (char& c : text)
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    return text;
}

// A name in lines of about so many letters, never cutting a word.
inline std::vector<std::string> wrap_name(const std::string& name, size_t most) {
    std::vector<std::string> lines;
    std::string word;
    const auto put = [&] {
        if (word.empty()) return;
        if (!lines.empty() && lines.back().size() + 1 + word.size() <= most) lines.back() += " " + word;
        else lines.push_back(word);
        word.clear();
    };
    for (const char c : upper_case(name)) {
        if (c == ' ') put();
        else word += c;
    }
    put();
    return lines;
}

inline void add_parts(const std::vector<AnvilPart>& parts, std::vector<PanelLine>& lines) {
    for (const AnvilPart& part : parts)
        lines.push_back({upper_case(part.name),
                         std::to_string(std::clamp(part.have, 0, 9999)) + "/" + std::to_string(std::clamp(part.need, 0, 9999)),
                         part.have >= part.need ? PanelLine::Good : PanelLine::Bad, part.item});
}

inline std::vector<PanelLine> bench_lines(const AnvilBench& bench) {
    std::vector<PanelLine> lines{{upper_case(bench.name), "", PanelLine::Title, ""},
                                 {"TIER " + std::to_string(bench.tier), "", PanelLine::Plain, ""},
                                 {"CHESTS NEARBY", std::to_string(std::max(bench.chests, 0)), PanelLine::Dim, ""}};
    if (bench.tier >= bench.most) {
        lines.push_back({"HIGHEST TIER", "", PanelLine::Dim, ""});
        return lines;
    }
    lines.push_back({"TIER " + std::to_string(bench.tier + 1) + " NEEDS", "", PanelLine::Plain, ""});
    add_parts(bench.parts, lines);
    return lines;
}

// What's on the right: the weapon you reach for, or the one you're making.
inline std::vector<PanelLine> parts_lines(const Anvil& anvil) {
    std::vector<PanelLine> lines;
    if (anvil.upgrading) {
        lines.push_back({"TIER " + std::to_string(anvil.bench.tier + 1), "", PanelLine::Title, ""});
        add_parts(anvil.bench.parts, lines);
        return lines;
    }
    if (anvil.stage == Anvil::Stage::Metals || anvil.stage == Anvil::Stage::Idle || anvil.stage == Anvil::Stage::Laying) return lines;
    const int shown = anvil.picked >= 0 ? anvil.picked : anvil.looked_at;
    if (shown < 0 || shown >= static_cast<int>(anvil.choices.size())) {
        lines.push_back({"INGREDIENTS", "", PanelLine::Title, ""});
        lines.push_back({"REACH FOR A WEAPON", "", PanelLine::Dim, ""});
        return lines;
    }
    const AnvilChoice& choice = anvil.choices[static_cast<size_t>(shown)];
    lines.push_back({upper_case(choice.name), "", PanelLine::Title, ""});
    add_parts(choice.parts, lines);
    if (choice.lock < 0) lines.push_back({"RECIPE NOT DISCOVERED", "", PanelLine::Bad, ""});
    else if (choice.lock > 0) lines.push_back({"NEEDS ANVIL TIER " + std::to_string(choice.lock), "", PanelLine::Bad, ""});
    else lines.push_back({"HAMMER BLOWS", std::to_string(choice.blows), PanelLine::Dim, ""});
    return lines;
}

constexpr int kPanelLine = kGlyphRows + 5, kPanelEdge = 5, kPanelIcon = 13;  // in letters' own pixels

struct PanelSize {
    int columns = 0, rows = 0;
};

inline PanelSize panel_size(const std::vector<PanelLine>& lines) {
    PanelSize size{96, 2 * kPanelEdge + kPanelLine * static_cast<int>(lines.size())};
    for (const PanelLine& line : lines)
        size.columns = std::max(size.columns, 2 * kPanelEdge + (line.item.empty() ? 0 : kPanelIcon) + text_width(line.text) +
                                                  (line.count.empty() ? 0 : 8 + text_width(line.count)));
    return size;
}

// Where a line's item goes on the panel's picture, from its middle, x right and y up, in letters' own pixels.
inline Vec3 panel_icon(const PanelSize& size, int line) {
    return {static_cast<float>(kPanelEdge) + 5 - 0.5f * static_cast<float>(size.columns),
            0.5f * static_cast<float>(size.rows) - static_cast<float>(kPanelEdge + kPanelLine * line) - 0.5f * kPanelLine, 0};
}

inline AmmoPicture draw_panel(const std::vector<PanelLine>& lines) {
    constexpr int kPixel = 4;
    // Hytale's own colors for a panel, its text, and materials you have or lack.
    constexpr uint8_t kBack[4] = {16, 24, 36, 225}, kEdge[4] = {70, 92, 120, 255};
    constexpr uint8_t kInks[5][4] = {{204, 211, 221, 255}, {255, 255, 255, 255}, {150, 170, 175, 255}, {72, 209, 133, 255}, {235, 84, 84, 255}};
    const PanelSize size = panel_size(lines);
    AmmoPicture picture;
    picture.width = size.columns * kPixel, picture.height = size.rows * kPixel;
    picture.rgba.resize(static_cast<size_t>(picture.width * picture.height * 4));
    // x from the left, y from the top; the picture's first row is its lowest.
    const auto fill = [&](int x, int y, const uint8_t* ink) {
        for (int py = 0; py < kPixel; ++py)
            for (int px = 0; px < kPixel; ++px)
                std::copy_n(ink, 4, &picture.rgba[static_cast<size_t>((((size.rows - 1 - y) * kPixel + py) * picture.width + x * kPixel + px) * 4)]);
    };
    for (int y = 0; y < size.rows; ++y)
        for (int x = 0; x < size.columns; ++x)
            fill(x, y, x == 0 || y == 0 || x == size.columns - 1 || y == size.rows - 1 ? kEdge : kBack);
    const auto write = [&](const std::string& text, int left, int top, const uint8_t* ink) {
        for (const char c : text) {
            const Glyph* g = glyph(c);
            if (!g) continue;
            for (int y = 0; y < kGlyphRows; ++y)
                for (int x = 0; x < g->width; ++x)
                    if (g->rows[y] >> (g->width - 1 - x) & 1) fill(left + x, top + y, ink);
            left += g->width + 1;
        }
    };
    for (size_t i = 0; i < lines.size(); ++i) {
        const PanelLine& line = lines[i];
        const int top = kPanelEdge + kPanelLine * static_cast<int>(i) + 2;
        write(line.text, kPanelEdge + (line.item.empty() ? 0 : kPanelIcon), top, kInks[line.ink]);
        write(line.count, size.columns - kPanelEdge - text_width(line.count), top, kInks[line.ink]);
    }
    return picture;
}

// Tells one panel's lines from another's.
inline std::string panel_key(const std::vector<PanelLine>& lines) {
    std::string key;
    for (const PanelLine& line : lines) key += line.text + '\t' + line.count + '\t' + static_cast<char>('0' + line.ink) + (line.item.empty() ? "\n" : "+\n");
    return key;
}

}  // namespace hvr
