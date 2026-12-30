// The list of controls that greets a new player in their first world: what each
// button does, ticked off as they try it. Platform-free.
#pragma once

#include <string>
#include <vector>

#include "anvil_panel.h"

namespace hvr {

// What the buttons are called on the controllers in your hands.
struct ControllerNames {
    const char* move = "Left stick";
    const char* turn = "Right stick";
    const char* jump = "A";
    const char* back = "B";
    const char* pack = "X";
    const char* menu = "Y";
    const char* hit = "Right trigger";
    const char* use = "Left trigger";
};

// type: SteamVR's name for the kind of controller.
inline ControllerNames controller_names(const std::string& type, bool swap_sticks, bool left_handed) {
    ControllerNames names;
    if (type == "knuckles") {
        names.jump = "Right A", names.back = "Right B", names.pack = "Left A", names.menu = "Left B";
    } else if (type == "vive_controller") {
        names = {"Left trackpad", "Right trackpad", "Right trackpad click", "Right menu", "Left trackpad click, low", "Left menu"};
    }
    if (swap_sticks) {
        const char* move = names.move;
        names.move = names.turn, names.turn = move;
    }
    if (left_handed) names.hit = "Left trigger", names.use = "Right trigger";
    return names;
}

struct FirstSteps {
    enum Step { Walk, Turn, Jump, Hit, Use, Open, Pack, Menu, kSteps };
    static constexpr float kThanks = 3.0f;  // seconds it stays once everything is done

    bool done[kSteps] = {};

    // now: what the player does this frame. close: the button for that. True
    // once it's over, for good.
    bool step(const bool now[kSteps], bool close, float dt) {
        bool all = true;
        for (int i = 0; i < kSteps; ++i) done[i] = done[i] || now[i], all = all && done[i];
        if (all) thanked_ += dt;
        return close || thanked_ >= kThanks;
    }

    // backpack: the inventory button opens the mod's own.
    std::vector<PanelLine> lines(const ControllerNames& names, bool backpack) const {
        const auto line = [&](Step step, const char* what, const std::string& button) {
            return PanelLine{what, button, done[step] ? PanelLine::Good : PanelLine::Plain, ""};
        };
        return {{"FIRST STEPS IN VR", "", PanelLine::Title, ""},
                line(Walk, "Walk", names.move),
                line(Turn, "Turn, change item", names.turn),
                line(Jump, "Jump", names.jump),
                line(Hit, "Hit: swing your arm, or", names.hit),
                line(Use, "Use or place", names.use),
                line(Open, "Open doors and chests", "Right grip"),
                line(Pack, backpack ? "Your backpack" : "Inventory", names.pack),
                line(Menu, "Settings. Hold: chat, map", names.menu),
                {"Close this list", names.back, PanelLine::Dim, ""}};
    }

private:
    float thanked_ = 0;
};

}  // namespace hvr
