// Draws the radial menu with Dear ImGui.
#pragma once

#include <imgui.h>

#include <cmath>
#include <string>
#include <vector>

#include "../core/radial.h"

namespace hvr {

// marked: the slice in use now, with a bright rim (-1 = none).
inline void draw_radial(ImDrawList* draw, ImFont* font, float font_size, ImVec2 center, float radius, int hover,
                        const std::vector<std::string>& labels, const char* middle_text, int marked = -1) {
    const ImU32 back = IM_COL32(19, 22, 27, 235), slice_color = IM_COL32(40, 43, 52, 255);
    const ImU32 accent = IM_COL32(250, 189, 71, 255), text = IM_COL32(237, 240, 245, 255);
    const ImU32 dark = IM_COL32(20, 18, 13, 255), dim = IM_COL32(160, 167, 180, 255);
    const float inner = radius * 0.42f, middle = (radius + inner) * 0.5f, thick = radius - inner;
    const auto centered_text = [&](const char* line, float size, ImVec2 at, ImU32 color) {
        // Lines are centered one by one.
        std::string rest = line;
        int lines = 1;
        for (const char c : rest) lines += c == '\n';
        float y = at.y - size * static_cast<float>(lines) * 0.5f;
        while (true) {
            const size_t end = rest.find('\n');
            const std::string one = rest.substr(0, end);
            const float width = font->CalcTextSizeA(size, 1e9f, 0, one.c_str()).x;
            draw->AddText(font, size, {at.x - width * 0.5f, y}, color, one.c_str());
            if (end == std::string::npos) break;
            rest = rest.substr(end + 1);
            y += size;
        }
    };
    draw->AddCircleFilled(center, radius * 1.05f, back, 96);
    const float width = 2 * 3.14159265f / static_cast<float>(labels.size());
    for (int i = 0; i < static_cast<int>(labels.size()); ++i) {
        const float at = width * static_cast<float>(i) - 0.5f * 3.14159265f;  // the first one is at the top
        const bool on = i == hover;
        draw->PathArcTo(center, middle, at - width * 0.5f + 0.025f, at + width * 0.5f - 0.025f, 32);
        draw->PathStroke(on ? accent : slice_color, 0, thick);
        if (i == marked) {
            draw->PathArcTo(center, radius * 1.02f, at - width * 0.5f + 0.025f, at + width * 0.5f - 0.025f, 32);
            draw->PathStroke(accent, 0, radius * 0.03f);
        }
        centered_text(labels[i].c_str(), font_size, {center.x + std::cos(at) * middle, center.y + std::sin(at) * middle},
                      on ? dark : text);
    }
    centered_text(middle_text, font_size * 0.8f, center, dim);
}

}  // namespace hvr
