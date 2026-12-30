// SteamVR session: starts and stops VR, reads the headset and controllers,
// and shows Hytale in the headset.
#pragma once

#include <string>
#include <vector>

#include "../core/settings.h"
#include "../core/vrmath.h"

namespace hvr::session {

enum class State { Off, Starting, Running, Failed };

void request_start();
void request_stop();
State state();
std::string status_text();
std::string headset_name();

// Each frame on the render thread, before the menu draws.
struct FrameContext {
    const Settings* settings = nullptr;
    bool menu_open = false;
    bool game_relative = false;   // Hytale is in mouse-look mode
    int window_points_w = 0, window_points_h = 0;
    float render_aspect = 16.0f / 9.0f;  // width / height of what Hytale draws
};
void begin_frame(const FrameContext& context);
// After the menu has drawn into the window: show the frame in the headset.
void end_frame(int pixels_w, int pixels_h, const Settings& settings);

void recenter();
void force_world();  // treat the current scene as a world now
bool take_menu_button();  // the controller's menu button was pressed
void open_chat();         // open Hytale's chat with the keyboard, once our menu is closed
// The radial menu, for drawing: whether it's up, and the slice pointed at (-1 = none).
struct Radial {
    bool open = false;
    int hover = -1;
    int marked = -1;  // the slice in use now
    std::vector<std::string> labels;
    std::string middle;  // what to do, or what's wrong
};
Radial radial();
bool plugin_connected();  // the Hytale VR server plugin is answering
std::string plugin_mismatch();  // what to say when it is from another release than this mod, or nothing
int eye_pixels();         // how many pixels SteamVR wants in each eye's image (0 until VR is running)


// What you're holding, for placing its grip areas from the menu. Places are
// in centimeters at item size 1, in the item's axes (see GripEdit), before
// your own changes.
struct HeldGrips {
    int key = 0;        // its number in item_grips, 0 when nothing is held
    Vec3 regrip, raised;  // see keep_place
    std::string name;   // empty when Hytale draws it
    bool two_handed = false;   // your other hand can hold it by itself
    bool bow = false, crossbow = false;
    bool other_hand = false;   // that one is tracked
    Vec3 other_at, second_at, spot_at;
};
HeldGrips held_grips();
void show_grip_areas();  // for this frame, at full strength
// Shows the hotbar on your hand for a moment, though the menu is open.
void show_hotbar();
// What a grab at this place on your body takes out (see BodyPlace), for the
// menu: the item's name, or its slot when the server plugin hasn't said.
std::string body_item(const Settings& s, int place);

}  // namespace hvr::session
