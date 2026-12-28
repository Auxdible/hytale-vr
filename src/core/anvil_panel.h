// The panels beside a bench you craft at by hand: the bench and what would make it
// better on your left, what something takes on your right, as on Hytale's own
// screen for it. Platform-free.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "ammo_label.h"
#include "anvil.h"
#include "ui_skin.h"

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

// The plugin's own words come in capitals: "METALS" as "metals".
inline std::string lower_case(std::string text) {
    for (char& c : text)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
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
    for (const char c : name) {
        if (c == ' ') put();
        else word += c;
    }
    put();
    return lines;
}

// times: how many of the thing they make.
inline void add_parts(const std::vector<AnvilPart>& parts, std::vector<PanelLine>& lines, int times = 1) {
    for (const AnvilPart& part : parts)
        lines.push_back({part.name,
                         std::to_string(std::clamp(part.have, 0, 9999)) + "/" + std::to_string(std::clamp(part.need * times, 0, 9999)),
                         part.have >= part.need * times ? PanelLine::Good : PanelLine::Bad, part.item});
}

inline const char* strokes(Anvil::Motion motion) {
    switch (motion) {
        case Anvil::Motion::Chop: return "Chops";
        case Anvil::Motion::Shake: return "Shakes";
        case Anvil::Motion::Stir: return "Half circles";
        default: return "Hammer blows";
    }
}

// percent: how far along what's in it is, at one that works by itself; -1 for nothing.
inline std::vector<PanelLine> bench_lines(const AnvilBench& bench, int percent = -1) {
    std::vector<PanelLine> lines{{upper_case(bench.name), "", PanelLine::Title, ""},
                                 {"Tier " + std::to_string(bench.tier), "", PanelLine::Plain, ""},
                                 {"Chests nearby", std::to_string(std::max(bench.chests, 0)), PanelLine::Dim, ""}};
    if (percent >= 0) lines.push_back({"Working", std::to_string(std::min(percent, 100)) + "%", PanelLine::Good, ""});
    if (bench.tier >= bench.most) {
        lines.push_back({"Highest tier", "", PanelLine::Dim, ""});
        return lines;
    }
    lines.push_back({"Tier " + std::to_string(bench.tier + 1) + " needs", "", PanelLine::Plain, ""});
    add_parts(bench.parts, lines);
    return lines;
}

// What's on the right at a furnace and the like: the stack you reach for or carry.
inline std::vector<PanelLine> good_lines(const Anvil& anvil) {
    const BenchGood* good = nullptr;
    if (anvil.looked_at >= 0 && anvil.looked_at < static_cast<int>(anvil.goods.size())) good = &anvil.goods[static_cast<size_t>(anvil.looked_at)];
    for (int h = 0; h < 2; ++h)
        if (anvil.carrying[h]) good = &anvil.carried[h];
    if (!good) return {};
    std::vector<PanelLine> lines{{upper_case(good->name), std::to_string(good->count), PanelLine::Title, ""}};
    switch (good->where()) {
        case BenchGood::In: lines.push_back({"Being worked on", "", PanelLine::Dim, ""}); break;
        case BenchGood::Fuel: lines.push_back({"Fuel in the fire", "", PanelLine::Dim, ""}); break;
        case BenchGood::Out: lines.push_back({"Done: lift it out", "", PanelLine::Good, ""}); break;
        case BenchGood::YourFuel: lines.push_back({"Burns as fuel", "", PanelLine::Dim, ""}); break;
        case BenchGood::Yours:
            if (good->too_good) lines.push_back({"Needs a higher tier", "", PanelLine::Bad, ""});
            if (good->makes.empty()) break;
            lines.push_back({std::to_string(good->each) + " make", "", PanelLine::Plain, ""});
            for (const AnvilPart& made : good->makes) lines.push_back({made.name, std::to_string(made.need), PanelLine::Plain, made.item});
            lines.push_back({"Seconds", std::to_string(good->seconds), PanelLine::Dim, ""});
            break;
    }
    return lines;
}

// What's on the right: the thing you reach for, or the one you're making.
inline std::vector<PanelLine> parts_lines(const Anvil& anvil) {
    if (anvil.stage == Anvil::Stage::Loading) return good_lines(anvil);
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
        lines.push_back({"Reach for one", "", PanelLine::Dim, ""});
        return lines;
    }
    const AnvilChoice& choice = anvil.choices[static_cast<size_t>(shown)];
    lines.push_back({upper_case(choice.name), "", PanelLine::Title, ""});
    const bool making = anvil.picked >= 0;
    add_parts(choice.parts, lines, making ? anvil.amount : 1);
    if (choice.lock < 0) lines.push_back({"Recipe not discovered", "", PanelLine::Bad, ""});
    else if (choice.lock > 0) lines.push_back({"Needs tier " + std::to_string(choice.lock), "", PanelLine::Bad, ""});
    else lines.push_back({strokes(anvil.motion), std::to_string(choice.blows), PanelLine::Dim, ""});
    if (making && anvil.amount > 1) lines.push_back({"Making", std::to_string(anvil.amount), PanelLine::Plain, ""});
    return lines;
}

// In Hytale's interface units: its container, with a dark header for the title.
constexpr int kPanelLine = 26, kPanelEdge = 18, kPanelIcon = 28, kPanelHead = 38, kPanelScale = 2;
constexpr float kPanelText = 20, kPanelTitle = 19;

struct PanelSize {
    int columns = 0, rows = 0;
    int titles = 0;  // how many lines stand in the header

    // The middle of a line, down from the top.
    float line_at(int line) const {
        if (line < titles) return 0.5f * static_cast<float>(kPanelHead) + 3 + static_cast<float>(24 * line);
        return static_cast<float>(head() + 10 + kPanelLine * (line - titles)) + 0.5f * kPanelLine;
    }
    int head() const { return titles ? kPanelHead + 24 * (titles - 1) : 8; }
};

inline PanelSize panel_size(const std::vector<PanelLine>& lines) {
    PanelSize size{230, 0, 0};
    while (size.titles < static_cast<int>(lines.size()) && lines[static_cast<size_t>(size.titles)].ink == PanelLine::Title) ++size.titles;
    for (size_t i = 0; i < lines.size(); ++i) {
        const PanelLine& line = lines[i];
        const bool title = static_cast<int>(i) < size.titles;
        const float wide = ui::text_width(line.text, title ? ui::Font::Title : ui::Font::Body, title ? kPanelTitle : kPanelText) +
                           (line.count.empty() ? 0 : 20 + ui::text_width(line.count, ui::Font::Bold, kPanelText));
        size.columns = std::max(size.columns, 2 * kPanelEdge + (line.item.empty() ? 0 : kPanelIcon) + static_cast<int>(std::ceil(wide)));
    }
    size.rows = size.head() + 10 + kPanelLine * (static_cast<int>(lines.size()) - size.titles) + 18;
    return size;
}

// Where a line's item goes on the panel's picture, from its middle, x right and y up, in its units.
inline Vec3 panel_icon(const PanelSize& size, int line) {
    return {static_cast<float>(kPanelEdge) + 11 - 0.5f * static_cast<float>(size.columns), 0.5f * static_cast<float>(size.rows) - size.line_at(line), 0};
}

inline AmmoPicture draw_panel(const std::vector<PanelLine>& lines) {
    constexpr ui::Color kInks[5] = {ui::kText, ui::kTitleText, ui::kDimText, ui::kGood, ui::kBad};
    const PanelSize size = panel_size(lines);
    const float wide = static_cast<float>(size.columns), high = static_cast<float>(size.rows), head = static_cast<float>(size.head());
    ui::Canvas canvas(wide, high, kPanelScale);
    if (size.titles) {
        if (!canvas.patch("Common/ContainerPatch", 0, head, wide, high - head, 23, 23))
            canvas.frame(0, 0, wide, high, ui::kPanel, ui::kPanelEdge, 3, 6);
        if (!canvas.patch("Common/ContainerHeader", 0, 0, wide, head, 50, 0)) canvas.fill(3, 3, wide - 6, head - 3, ui::kHeader, 3);
    } else if (!canvas.patch("Common/ContainerFullPatch", 0, 0, wide, high, 23, 23)) {
        canvas.frame(0, 0, wide, high, ui::kPanel, ui::kPanelEdge, 3, 6);
    }
    for (size_t i = 0; i < lines.size(); ++i) {
        const PanelLine& line = lines[i];
        const bool title = static_cast<int>(i) < size.titles;
        const float at = size.line_at(static_cast<int>(i)), left = static_cast<float>(kPanelEdge + (line.item.empty() ? 0 : kPanelIcon));
        if (!line.item.empty()) canvas.fill(kPanelEdge - 4, at - 12, wide - 2 * kPanelEdge + 8, 24, {ui::kDark.r, ui::kDark.g, ui::kDark.b, 150}, 3);
        canvas.text(line.text, left, at, title ? ui::Font::Title : ui::Font::Body, title ? kPanelTitle : kPanelText, kInks[line.ink]);
        if (!line.count.empty())
            canvas.text(line.count, wide - kPanelEdge - ui::text_width(line.count, ui::Font::Bold, kPanelText), at, ui::Font::Bold, kPanelText,
                        title ? ui::kGoldText : kInks[line.ink]);
    }
    return canvas.label();
}

// Tells one panel's lines from another's.
inline std::string panel_key(const std::vector<PanelLine>& lines) {
    std::string key;
    for (const PanelLine& line : lines) key += line.text + '\t' + line.count + '\t' + static_cast<char>('0' + line.ink) + (line.item.empty() ? "\n" : "+\n");
    return key;
}

}  // namespace hvr
