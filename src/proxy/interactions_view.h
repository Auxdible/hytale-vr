// Draws the list of interactions (see interactions.h) with Dear ImGui.
#pragma once

#include <imgui.h>

#include <cstring>
#include <string>

#include "../core/interactions.h"

namespace hvr {

// details(it): draws the settings that belong to an interaction that's on, and
// says whether one changed. True when anything changed.
template <typename Details>
bool draw_interactions(Settings& s, ImFont* heading, ImVec4 dim, bool plugin, Details&& details) {
    bool changed = false;
    const auto hint = [&](const std::string& text) {
        ImGui::PushStyleColor(ImGuiCol_Text, dim);
        ImGui::TextWrapped("%s", text.c_str());
        ImGui::PopStyleColor();
    };
    hint(plugin ? "Switch each thing you do with your hands and body on or off. Off, the buttons still do it where "
                  "Hytale has one."
                : "The server plugin isn't connected, so those marked with * wait for it. It's installed for single "
                  "player worlds, and answers once you're in one.");
    if (ImGui::Button("Back to normal")) reset_interactions(s), changed = true;
    ImGui::SameLine();
    if (ImGui::Button("All off")) set_all_interactions(s, false), changed = true;
    const char* group = "";
    bool open = false;
    for (const Interaction& it : kInteractions) {
        if (std::strcmp(group, it.group) != 0) {
            group = it.group;
            int all = 0, on = 0;
            for (const Interaction& other : kInteractions)
                if (std::strcmp(group, other.group) == 0) ++all, on += other.get(s);
            const std::string title =
                std::string(group) + "  (" + std::to_string(on) + " of " + std::to_string(all) + " on)###" + group;
            ImGui::PushFont(heading);
            open = ImGui::CollapsingHeader(title.c_str(), &it == kInteractions ? ImGuiTreeNodeFlags_DefaultOpen : 0);
            ImGui::PopFont();
        }
        if (!open) continue;
        ImGui::PushID(it.label);
        bool on = it.get(s);
        const std::string label = std::string(it.label) + (it.needs_plugin && !plugin ? " *" : "") + "###on";
        if (ImGui::Checkbox(label.c_str(), &on)) it.set(s, on), changed = true;
        hint(it.hint);
        if (on) {
            ImGui::Indent();
            changed |= details(it);
            ImGui::Unindent();
        }
        ImGui::PopID();
    }
    return changed;
}

}  // namespace hvr
