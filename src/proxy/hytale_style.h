// Hytale's look for what the mod draws with Dear ImGui: its fonts, its colors
// and its own pictures of buttons and frames, put into ImGui's font texture.
// Without Hytale's files (see ui_files.h) the same things are plain shapes.
#pragma once

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <utility>

#include "../core/ui_skin.h"

namespace hvr::style {

inline ImVec4 color(ui::Color c, float alpha = -1) {
    return {static_cast<float>(c.r) / 255, static_cast<float>(c.g) / 255, static_cast<float>(c.b) / 255, alpha < 0 ? static_cast<float>(c.a) / 255 : alpha};
}
inline ImU32 ink(ui::Color c) { return IM_COL32(c.r, c.g, c.b, c.a); }

struct Look {
    float scale = 1;           // pixels to a unit of Hytale's interface
    ImFont* body = nullptr;
    ImFont* bold = nullptr;    // for buttons, tabs and labels
    ImFont* title = nullptr;
    std::map<std::string, int> pictures;  // where in the font texture
};
inline Look& look() {
    static Look l;
    return l;
}

// Fills ImGui's font texture. fallback: a font file for when Hytale's aren't there, or null.
inline void load(float scale, const char* fallback) {
    Look& l = look();
    l.scale = scale;
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    atlas->TexDesiredWidth = 2048;
    const auto font = [&](ui::Font which, float size) -> ImFont* {
        const auto& file = ui::skin().fonts[static_cast<int>(which)];
        ImFontConfig config;
        config.FontDataOwnedByAtlas = false;
        if (!file.empty())
            if (ImFont* f = atlas->AddFontFromMemoryTTF(const_cast<uint8_t*>(file.data()), static_cast<int>(file.size()), size * scale, &config)) return f;
        if (fallback)
            if (ImFont* f = atlas->AddFontFromFileTTF(fallback, size * scale)) return f;
        ImFontConfig plain;
        plain.SizePixels = 0.8f * size * scale;
        return atlas->AddFontDefault(&plain);
    };
    l.body = font(ui::Font::Body, 20);
    l.bold = font(ui::Font::Bold, 21);
    l.title = font(ui::Font::Title, 20);
    for (const char* name : {"Common/Buttons/Primary", "Common/Buttons/Primary_Hovered", "Common/BackButton", "Common/BackButtonHovered",
                             "Common/ContainerHeader", "Common/ContainerPatch", "Common/ContainerDecorationTop",
                             "Common/ContainerDecorationBottom", "Common/ContainerCloseButton", "Common/SliderHandle"})
        if (const ui::Picture* p = ui::picture(name)) l.pictures[name] = atlas->AddCustomRectRegular(p->width + 2, p->height + 2);
    unsigned char* pixels = nullptr;
    int width = 0, height = 0;
    atlas->GetTexDataAsRGBA32(&pixels, &width, &height);
    for (const auto& [name, index] : l.pictures) {
        const ImFontAtlasCustomRect* at = atlas->GetCustomRectByIndex(index);
        const ui::Picture* p = ui::picture(name);
        if (!pixels || !at->IsPacked()) continue;
        // With its edge once more around it, so nothing next to it bleeds in.
        for (int y = 0; y < p->height + 2; ++y)
            for (int x = 0; x < p->width + 2; ++x) {
                const int from = (std::clamp(y - 1, 0, p->height - 1) * p->width + std::clamp(x - 1, 0, p->width - 1)) * 4;
                std::memcpy(pixels + (static_cast<size_t>(at->Y + y) * static_cast<size_t>(width) + static_cast<size_t>(at->X + x)) * 4, &p->rgba[static_cast<size_t>(from)], 4);
            }
    }
}

// One of Hytale's pictures over a place, its corners kept: border is in units. False without it.
inline bool patch(ImDrawList* draw, const char* name, ImVec2 min, ImVec2 max, float border_x = 0, float border_y = 0) {
    const Look& l = look();
    const auto it = l.pictures.find(name);
    if (it == l.pictures.end()) return false;
    const ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    const ImFontAtlasCustomRect& at = atlas->CustomRects[it->second];
    if (!at.IsPacked()) return false;
    const float u0 = static_cast<float>(at.X + 1), v0 = static_cast<float>(at.Y + 1);
    const float w = static_cast<float>(at.Width - 2), h = static_cast<float>(at.Height - 2);
    const float bx = std::min(border_x * l.scale, 0.5f * (max.x - min.x)), by = std::min(border_y * l.scale, 0.5f * (max.y - min.y));
    const float tx = std::min(2 * border_x, 0.5f * w), ty = std::min(2 * border_y, 0.5f * h);
    const float x[4] = {min.x, min.x + bx, max.x - bx, max.x}, y[4] = {min.y, min.y + by, max.y - by, max.y};
    const float u[4] = {u0, u0 + tx, u0 + w - tx, u0 + w}, v[4] = {v0, v0 + ty, v0 + h - ty, v0 + h};
    const ImVec2 one = atlas->TexUvScale;
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 3; ++column) {
            if (x[column + 1] <= x[column] || y[row + 1] <= y[row]) continue;
            draw->AddImage(atlas->TexID, {x[column], y[row]}, {x[column + 1], y[row + 1]}, {u[column] * one.x, v[row] * one.y},
                           {u[column + 1] * one.x, v[row + 1] * one.y});
        }
    return true;
}

inline void apply() {
    ImGuiStyle& style = ImGui::GetStyle();
    style = ImGuiStyle();
    style.WindowRounding = 0;
    style.ChildRounding = 4;
    style.FrameRounding = 3;
    style.GrabRounding = 2;
    style.PopupRounding = 4;
    style.TabRounding = 3;
    style.WindowBorderSize = 0;
    style.PopupBorderSize = 2;
    style.FrameBorderSize = 2;
    style.WindowPadding = {28, 20};
    style.FramePadding = {12, 7};
    style.ItemSpacing = {10, 9};
    style.ItemInnerSpacing = {9, 6};
    style.GrabMinSize = 16;
    style.ScrollbarSize = 10;
    style.TabBarBorderSize = 2;
    style.TabBarOverlineSize = 0;
    style.CellPadding = {8, 5};
    ImVec4* c = style.Colors;
    const ImVec4 hover = color({53, 72, 104}), gold = color(ui::kGold);
    c[ImGuiCol_Text] = color(ui::kText);
    c[ImGuiCol_TextDisabled] = color(ui::kDimText);
    c[ImGuiCol_WindowBg] = {0, 0, 0, 0};
    c[ImGuiCol_PopupBg] = color({17, 24, 35});
    c[ImGuiCol_Border] = color(ui::kButtonEdge);
    c[ImGuiCol_FrameBg] = color(ui::kDark);
    c[ImGuiCol_FrameBgHovered] = color(ui::kButton);
    c[ImGuiCol_FrameBgActive] = color(ui::kButton);
    c[ImGuiCol_CheckMark] = color(ui::kText);
    c[ImGuiCol_Button] = color(ui::kButton);
    c[ImGuiCol_ButtonHovered] = hover;
    c[ImGuiCol_ButtonActive] = color({37, 63, 96});
    c[ImGuiCol_Header] = color(ui::kButton);
    c[ImGuiCol_HeaderHovered] = hover;
    c[ImGuiCol_HeaderActive] = hover;
    c[ImGuiCol_Tab] = {0, 0, 0, 0};
    c[ImGuiCol_TabHovered] = color(ui::kGold, 0.25f);
    c[ImGuiCol_TabSelected] = color(ui::kGold, 0.22f);
    c[ImGuiCol_Separator] = color(ui::kPanelEdge);
    c[ImGuiCol_ScrollbarBg] = color(ui::kDark);
    c[ImGuiCol_ScrollbarGrab] = color(ui::kButtonEdge);
    c[ImGuiCol_ScrollbarGrabHovered] = gold;
    c[ImGuiCol_ScrollbarGrabActive] = gold;
    c[ImGuiCol_TableBorderLight] = color(ui::kPanelEdge);
    c[ImGuiCol_TableRowBgAlt] = color(ui::kDark, 0.35f);
    c[ImGuiCol_NavCursor] = gold;
    style.ScaleAllSizes(look().scale);
}

inline void centered(ImDrawList* draw, ImFont* font, ImVec2 min, ImVec2 max, ImU32 color, const char* text) {
    const ImVec2 size = font->CalcTextSizeA(font->FontSize, 1e9f, 0, text);
    draw->AddText(font, font->FontSize, {std::floor((min.x + max.x - size.x) * 0.5f), std::floor((min.y + max.y - size.y) * 0.5f)}, color, text);
}

constexpr float kHeader = 40;  // how high a window's title is, in units

// Hytale's container around the window being drawn, its title above it. The
// window itself scrolls; this doesn't.
inline void container(ImDrawList* draw, ImVec2 min, ImVec2 max, const char* title) {
    const Look& l = look();
    const float s = l.scale, top = min.y - kHeader * s, middle = std::floor((min.x + max.x) * 0.5f);
    if (!patch(draw, "Common/ContainerPatch", min, max, 23, 23)) {
        draw->AddRectFilled({min.x, top}, max, ink(ui::kPanel), 5 * s);
        draw->AddRect({min.x, top}, max, ink(ui::kPanelEdge), 5 * s, 0, 2 * s);
    }
    if (!patch(draw, "Common/ContainerHeader", {min.x, top}, {max.x, min.y}, 50, 0))
        draw->AddRectFilled({min.x + 2 * s, top + 2 * s}, {max.x - 2 * s, min.y}, ink(ui::kHeader), 4 * s, ImDrawFlags_RoundCornersTop);
    patch(draw, "Common/ContainerDecorationTop", {middle - 118 * s, top - 6 * s}, {middle + 118 * s, top + 5 * s});
    patch(draw, "Common/ContainerDecorationBottom", {middle - 118 * s, max.y - 5 * s}, {middle + 118 * s, max.y + 6 * s});
    centered(draw, l.title, {min.x, top + 5 * s}, {max.x, min.y}, ink(ui::kTitleText), title);
}

// Hytale's blue button, for the one thing a window is for.
inline bool primary_button(const char* label, ImVec2 size) {
    if (size.x < 0) size.x = ImGui::GetContentRegionAvail().x;
    const bool pressed = ImGui::InvisibleButton(label, size);
    const bool over = ImGui::IsItemHovered() || ImGui::IsItemFocused();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
    if (!patch(draw, over ? "Common/Buttons/Primary_Hovered" : "Common/Buttons/Primary", min, max, 12, 12)) {
        draw->AddRectFilled(min, max, ink(ui::kPrimary), 4 * look().scale);
        draw->AddRect(min, max, ink(over ? ui::kWhite : ui::kPrimaryEdge), 4 * look().scale, 0, 2 * look().scale);
    }
    centered(draw, look().bold, min, max, ink(ui::kText), label);
    return pressed;
}

// Hytale's slider: a thin dark track with a gold diamond, and the value beside it.
inline bool slider(const char* id, float* value, float min, float max, const char* format) {
    const float s = look().scale, side = 92 * s;
    ImGui::SetNextItemWidth(std::max(60 * s, ImGui::GetContentRegionAvail().x - side));
    // ImGui's own does the work, unseen.
    for (const ImGuiCol c : {ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive, ImGuiCol_SliderGrab, ImGuiCol_SliderGrabActive,
                             ImGuiCol_Border, ImGuiCol_Text})
        ImGui::PushStyleColor(c, ImVec4{0, 0, 0, 0});
    const bool changed = ImGui::SliderFloat(id, value, min, max, format, ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput);
    ImGui::PopStyleColor(7);
    const bool over = ImGui::IsItemHovered() || ImGui::IsItemActive() || ImGui::IsItemFocused();
    const ImVec2 low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float y = std::floor((low.y + high.y) * 0.5f), pad = 2 + 0.5f * ImGui::GetStyle().GrabMinSize;
    const float at = low.x + pad + std::clamp((*value - min) / (max - min), 0.0f, 1.0f) * (high.x - low.x - 2 * pad);
    draw->AddRectFilled({low.x, y - 3 * s}, {high.x, y + 3 * s}, ink(ui::kDark), 2 * s);
    draw->AddRectFilled({low.x + s, y - 2 * s}, {at, y + 2 * s}, ink(ui::kBronze), 2 * s);
    const float half = (over ? 11.0f : 9.0f) * s;
    if (!patch(draw, "Common/SliderHandle", {at - half, y - half}, {at + half, y + half}))
        draw->AddQuadFilled({at, y - half}, {at + half, y}, {at, y + half}, {at - half, y}, ink(ui::kGold));
    char shown[64];
    std::snprintf(shown, sizeof(shown), format, static_cast<double>(*value));
    ImGui::SameLine(0, 10 * s);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(shown);
    return changed;
}

// Hytale's way out of a screen: the button to press in a gold frame, and what it does. Clicks, too.
inline bool back_button(const char* key, const char* label) {
    const Look& l = look();
    const float s = l.scale, wide = l.bold->CalcTextSizeA(l.bold->FontSize, 1e9f, 0, label).x;
    const bool pressed = ImGui::InvisibleButton(label, {60 * s + wide, 32 * s});
    const bool over = ImGui::IsItemHovered() || ImGui::IsItemFocused();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 min = ImGui::GetItemRectMin(), max{min.x + 48 * s, min.y + 32 * s};
    if (!patch(draw, over ? "Common/BackButtonHovered" : "Common/BackButton", min, max, 8, 8)) {
        draw->AddRectFilled(min, max, ink(ui::kPanel), 4 * s);
        draw->AddRect(min, max, ink(ui::kBronze), 4 * s, 0, 2 * s);
    }
    centered(draw, l.bold, min, max, ink(ui::kText), key);
    centered(draw, l.bold, {max.x + 12 * s, min.y}, {max.x + 12 * s + wide, max.y}, ink(over ? ui::kWhite : ui::kText), label);
    return pressed;
}

// The round cross at a window's corner.
inline bool close_button(float size) {
    const bool pressed = ImGui::InvisibleButton("close", {size, size});
    const bool over = ImGui::IsItemHovered();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax(), middle{(min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f};
    if (!patch(draw, "Common/ContainerCloseButton", min, max)) {
        const float r = size * 0.2f;
        draw->AddCircleFilled(middle, size * 0.48f, ink(ui::kBronze));
        draw->AddCircleFilled(middle, size * 0.42f, ink(ui::kPanel));
        draw->AddLine({middle.x - r, middle.y - r}, {middle.x + r, middle.y + r}, ink(ui::kGold), size * 0.07f);
        draw->AddLine({middle.x + r, middle.y - r}, {middle.x - r, middle.y + r}, ink(ui::kGold), size * 0.07f);
    }
    if (over) draw->AddCircle(middle, size * 0.49f, ink({255, 233, 138}), 0, size * 0.05f);
    return pressed;
}

}  // namespace hvr::style
