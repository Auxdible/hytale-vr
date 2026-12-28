// Draws the radial menu with Dear ImGui, as Hytale draws its own item wheel: a
// dark ring that fades out, thin lines between the slices and a blue glow on
// the one you point at.
#pragma once

#include <imgui.h>

#include <cmath>
#include <string>
#include <vector>

#include "../core/radial.h"
#include "../core/ui_skin.h"

namespace hvr {

// Part of a ring whose color runs from its inner edge to its outer one.
inline void draw_ring(ImDrawList* draw, ImVec2 center, float inner, float outer, float from, float to, ImU32 inside, ImU32 outside) {
    constexpr int kSteps = 24;
    const ImVec2 white = ImGui::GetFontTexUvWhitePixel();
    draw->PrimReserve(kSteps * 6, (kSteps + 1) * 2);
    const unsigned first = draw->_VtxCurrentIdx;
    for (int i = 0; i <= kSteps; ++i) {
        const float at = from + (to - from) * static_cast<float>(i) / kSteps, x = std::cos(at), y = std::sin(at);
        draw->PrimWriteVtx({center.x + x * inner, center.y + y * inner}, white, inside);
        draw->PrimWriteVtx({center.x + x * outer, center.y + y * outer}, white, outside);
    }
    for (unsigned i = 0; i < kSteps; ++i)
        for (const unsigned corner : {0u, 1u, 3u, 0u, 3u, 2u}) draw->PrimWriteIdx(static_cast<ImDrawIdx>(first + i * 2 + corner));
}

// marked: the slice in use now, with a gold rim (-1 = none).
inline void draw_radial(ImDrawList* draw, ImFont* font, float font_size, ImVec2 center, float radius, int hover,
                        const std::vector<std::string>& labels, const char* middle_text, int marked = -1) {
    const ImU32 dark = IM_COL32(24, 34, 46, 238), faded = IM_COL32(24, 34, 46, 0), line = IM_COL32(86, 102, 122, 130);
    const ImU32 glow = IM_COL32(88, 112, 176, 235), glow_out = IM_COL32(88, 112, 176, 70), gold = IM_COL32(228, 175, 74, 255);
    const ImU32 text = IM_COL32(219, 228, 231, 255), white = IM_COL32(255, 255, 255, 255), dim = IM_COL32(150, 169, 190, 255);
    const float inner = radius * 0.42f, middle = radius * 0.73f, all = 2 * 3.14159265f;
    const auto centered_text = [&](const char* what, float size, ImVec2 at, ImU32 color) {
        // Lines are centered one by one.
        std::string rest = what;
        int lines = 1;
        for (const char c : rest) lines += c == '\n';
        float y = at.y - size * static_cast<float>(lines) * 0.5f;
        while (true) {
            const size_t end = rest.find('\n');
            const std::string one = rest.substr(0, end);
            const float width = font->CalcTextSizeA(size, 1e9f, 0, one.c_str()).x;
            const ImVec2 left{at.x - width * 0.5f, y};
            draw->AddText(font, size, {left.x + size * 0.05f, left.y + size * 0.06f}, IM_COL32(12, 13, 18, 200), one.c_str());
            draw->AddText(font, size, left, color, one.c_str());
            if (end == std::string::npos) break;
            rest = rest.substr(end + 1);
            y += size;
        }
    };
    draw->AddCircleFilled(center, inner, IM_COL32(24, 34, 46, 190), 96);
    for (int i = 0; i < 4; ++i) {
        const float from = all * 0.25f * static_cast<float>(i);
        draw_ring(draw, center, inner, radius * 0.98f, from, from + all * 0.25f, dark, dark);
        draw_ring(draw, center, radius * 0.98f, radius * 1.18f, from, from + all * 0.25f, dark, faded);
    }
    const float width = all / static_cast<float>(labels.size());
    for (int i = 0; i < static_cast<int>(labels.size()); ++i) {
        const float at = width * static_cast<float>(i) - 0.25f * all;  // the first one is at the top
        const float from = at - width * 0.5f, to = at + width * 0.5f;
        if (i == hover) draw_ring(draw, center, inner, radius * 1.06f, from, to, glow, glow_out);
        if (i == marked) {
            draw->PathArcTo(center, radius * 1.03f, from + 0.03f, to - 0.03f, 32);
            draw->PathStroke(gold, 0, radius * 0.025f);
        }
    }
    for (int i = 0; labels.size() > 1 && i < static_cast<int>(labels.size()); ++i) {
        const float at = width * (static_cast<float>(i) - 0.5f) - 0.25f * all;
        draw->AddLine({center.x + std::cos(at) * inner, center.y + std::sin(at) * inner},
                      {center.x + std::cos(at) * radius, center.y + std::sin(at) * radius}, line, radius * 0.007f);
    }
    draw->AddCircle(center, inner, line, 96, radius * 0.01f);
    for (int i = 0; i < static_cast<int>(labels.size()); ++i) {
        const float at = width * static_cast<float>(i) - 0.25f * all;
        centered_text(labels[static_cast<size_t>(i)].c_str(), font_size, {center.x + std::cos(at) * middle, center.y + std::sin(at) * middle},
                      i == hover ? white : text);
    }
    centered_text(middle_text, font_size * 0.8f, center, dim);
}

}  // namespace hvr
