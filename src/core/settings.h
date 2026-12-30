// VR settings, stored as key=value lines in %LOCALAPPDATA%\HytaleVR\settings.ini.
#pragma once

#include <string>

namespace hvr {

// Key values are SDL3 scancodes, which name physical keys on any layout.
namespace scancode {
constexpr int A = 4, B = 5, D = 7, E = 8, F = 9, G = 10, M = 16, O = 18, P = 19, Q = 20, R = 21, S = 22, W = 26, X = 27, Z = 29;
constexpr int Digit1 = 30;  // to 9 after it
constexpr int Return = 40, Escape = 41, Tab = 43, Space = 44;
constexpr int F1 = 58, F6 = 63, F12 = 69, F13 = 104, F14 = 105, F15 = 106;
constexpr int LCtrl = 224, LShift = 225, LAlt = 226;
}  // namespace scancode

constexpr int kRadialUsual = 0x1ff;  // see radial.h: all but the last few

struct Settings {
    // VR
    bool vr_enabled = false;        // start VR with the game
    bool vsync_off_in_vr = true;    // SteamVR paces frames; vsync would halve them

    // World view: Hytale's own 3D, drawn once per eye
    bool world_view = true;
    bool room_walk = false;         // walking in your room walks your character
    bool no_occlusion = false;      // turn off Hytale's occlusion culling in 3D (stops pop-in, but draws far more)
    bool smooth_shading = true;     // more spots per pixel in Hytale's shadows and corners
    bool crisp_shadows = true;      // sun shadows with narrower soft edges than Hytale's
    bool corner_shading = true;     // Hytale's darkening where blocks meet
    bool draw_at_gaze = true;       // Hytale draws what's where you look, not what its turned camera faces
    bool batch_draws = true;        // draw runs of things for one eye, then the other: fewer switches, faster
    float hud_distance = 1.6f;      // meters
    float hud_width = 1.9f;         // meters
    float world_scale = 1.0f;       // Hytale blocks per meter of head movement
    float render_scale = 1.0f;      // Hytale draws at this many times the window's size while in VR (1 = off)
    // Instead, as many times as gives it as many pixels as each eye's image in
    // the headset, so the picture is sharp without drawing more than it shows.
    bool sharpness_auto = true;
    int turn_mode = 0;              // 0 snap, 1 smooth
    float snap_degrees = 30.0f;
    float smooth_speed = 120.0f;    // degrees per second at full stick
    bool tune_hytale = true;        // turn off view bobbing and camera shake in Hytale's own settings
    bool steady_view = true;        // smooths Hytale's camera sway out of the view while you walk
    bool toggle_sprint = true;      // a stick click starts sprinting until you stop moving
    bool walk_softly = true;        // a light push of the stick walks slowly
    int move_mode = 0;              // the stick moves you by 0 walking or 1 teleporting (needs the plugin)
    int climb_mode = 2;             // a grip at a block takes hold: 0 off, 1 ladders and vines, 2 any block (needs the plugin)
    bool stay_off_benches = true;   // walking up to a bench or chest doesn't put you on it (needs the plugin)
    bool swim_strokes = true;       // your arms swim (needs the plugin)
    bool row_boats = true;          // take a boat's oars in your hands and row (needs the plugin)
    bool pull_to_row = false;       // pulling the oars goes forward; else pushing does, as with real ones facing ahead
    float row_power = 1.0f;         // how much each stroke counts
    bool turn_with_boat = true;     // your view turns along with the boat you're in (needs the plugin)
    bool glider_lean = true;        // a glider flies the way you hold and tip it (needs the plugin)
    float glider_level = 35.0f;     // degrees your hands point up when it flies level; lower dives, higher slows down
    int move_with = 0;              // the stick walks where 0 your head or 1 your other hand points
    bool seated = false;            // playing sitting down: no crouching or walking by moving your head
    bool real_crouch = true;        // crouching in your room crouches your character
    float crouch_depth = 0.35f;     // meters your head drops before that counts as crouching
    float vignette = 0.5f;          // comfort: how much the edges darken while the stick moves or turns you (0 = off)

    bool vignette_carried = true;   // and while you fall, glide or get knocked back, without the stick
    bool wall_fade = true;          // black while your head is in a block (needs the server plugin)

    // Hands
    // Hytale's own first-person arms and held item. They are glued to your
    // head as one piece, so they stay hidden unless you want them back.
    bool show_arms = false;
    // Hytale's own hand and held item, carried by your controller instead.
    bool hytale_hand = true;
    bool real_items = true;         // held items are drawn from their own models (needs the plugin), not by Hytale
    float item_size = 1.0f;         // of the size Hytale gives it in your hand
    float item_turn = 180.0f;       // degrees it turns about the controller's up axis
    float item_tilt = 30.0f;        // degrees the item tips forward from the controller
    float grip_tilt = 0.0f;         // with your character's arms: degrees the item leans forward (+) or back
    float grip_turn = 0.0f;         // and degrees it turns about its own length
    float bow_grip = 0.0f;          // meters to move a bow up (+) or down through your hand from its middle
    // Held items you turned around from the menu: "model:how" pairs, how being
    // 1 spun about the handle, 2 end to end, 3 both.
    std::string item_fixes;
    // Items whose grip areas you moved from the menu (see grip_edit).
    std::string item_grips;
    bool two_hand_grip = true;      // your other hand on a weapon or tool's handle steers it
    bool hands_share_depth = true;  // held items can be in front of your hands (Hytale's depth)
    bool character_arms = true;     // your character's forearms and hands from Hytale's files, not blocky hands
    bool aim_actions_by_hand = true;  // placing, using and shooting go where your hand points (needs the plugin for its target)
    bool target_line = true;        // a line from your hand to what you'll interact with (needs the plugin)
    float arm_size = 0.4f;          // of your character's size in the world
    bool show_ammo = true;          // how many shots are left, beside a bow, crossbow or gun
    bool hotbar_on_hand = true;     // the hotbar floats over the left controller
    int hud_bottom = 0;             // the HUD in front of you then: 0 all of it, 1 without the hotbar, 2 without the health bar too
    bool wrist_display = true;      // health, stamina, mana and time on the back of the hotbar hand's wrist (needs the plugin)
    float wrist_width = 0.11f;      // meters
    float hotbar_width = 0.25f;     // meters
    float hotbar_height = 0.13f;    // its middle above the controller, meters
    bool touch_hotbar = true;       // your other hand's fingertip picks a slot of it
    float hotbar_left = 0.2604f;     // where the hotbar is in Hytale's HUD, as fractions of the window
    float hotbar_right = 0.69f;
    float hotbar_top = 0.843f;
    float hotbar_bottom = 0.995f;
    // The grip over a shoulder or at a hip takes out what hangs there: 0 what
    // fits from the hotbar, -1 nothing, or a slot from 1 to 9 (see body_grab.h).
    bool body_grab = true;
    int grab_shoulder = 0;          // over the shoulder of the hand that attacks
    int grab_other_shoulder = 0;
    int grab_hip = 0;
    int grab_other_hip = 0;
    bool show_gear = true;          // and you see it hanging there (needs the plugin)
    float hip_drop = 0.65f;         // meters from your eyes down to your hips
    bool backpack = true;           // your inventory is a backpack in front of you (needs the plugin; see backpack.h)
    float pack_size = 1.0f;
    bool chest_by_hand = true;      // a chest opens as rows over your backpack, not on Hytale's screen (needs both)
    bool held_map = true;           // Hytale's map is a sheet in your other hand, not on the panel
    float held_map_width = 0.6f;    // meters
    bool map_hints = true;          // the sheet says which buttons do what
    bool aim_with_hand = false;     // Hytale aims (and breaks and places) where the right controller points
    bool swing_to_hit = true;       // a quick swing of the right controller attacks
    float swing_speed = 2.2f;       // meters per second
    bool both_fists = true;         // your other hand punches and breaks things too, while it's empty
    bool swing_trail = true;        // a streak behind a blade you swing

    // Screen
    float screen_distance = 2.6f;   // meters
    float screen_width = 3.4f;      // meters
    float screen_height = 0.0f;     // meters above eye height
    bool show_floor = true;

    // Controllers
    bool controller_input = true;
    bool left_handed = false;       // laser and click on the left hand
    // The right stick moves you and the left one turns, clicks and all.
    bool swap_sticks = false;
    float haptics = 1.0f;           // how strongly the controllers vibrate (0 = off)
    bool damage_buzz = true;        // both controllers buzz when you lose health (needs the plugin)
    float look_speed = 900.0f;      // mouse pixels per second at full stick
    float deadzone = 0.18f;
    int key_jump = scancode::Space;
    int key_sprint = scancode::LShift;
    int key_crouch = scancode::LCtrl;
    int key_walk = scancode::LAlt;  // Hytale's Walk key, for walk_softly (0 = none)
    int key_inventory = scancode::Tab;
    int key_interact = scancode::F;
    int key_forward = scancode::W;
    int key_back = scancode::S;
    int key_left = scancode::A;
    int key_right = scancode::D;
    // These are the keys Hytale starts with. One you changed in Hytale's own
    // controls is pressed instead (see hytale_keys.h).
    // Hytale's ability, rotate and pick keys (its defaults). Ability 4 has no
    // keyboard key in Hytale, so the mod gives it F13 (a key no keyboard
    // presses by accident) in Hytale's settings; a key you bound in Hytale's
    // controls is used instead (0 = none).
    int key_ability1 = scancode::Q;
    int key_ability2 = scancode::E;
    int key_ability3 = scancode::R;
    int key_ability4 = scancode::F13;
    int key_rotate_block = scancode::R;
    int key_offhand = scancode::Z;    // Hytale's Show Utility Slot Selector, tapped to switch the off hand (0 = none)
    int key_chat = scancode::Return;  // Hytale's Toggle Chat (0 = none)
    // Holding the VR menu button in the world opens a radial menu of things
    // without a button of their own. Their keys are Hytale's defaults.
    bool radial_menu = true;
    int key_map = scancode::M;
    int key_players = scancode::P;
    int key_drop = scancode::G;
    int key_creative = scancode::B;
    int key_emotes = scancode::X;
    int key_game_mode = scancode::O;
    int key_screenshot = scancode::F12;
    // Hytale's Push to Talk and Toggle Voice Chat. If you never set these, the
    // mod gives them F14 and F15 in Hytale's settings, as with Ability 4 (0 = none).
    int key_talk = scancode::F14;
    int key_voice = scancode::F15;
    bool talk_button = true;        // holding the turning stick's click is push to talk; a tap recenters
    int radial_shown = kRadialUsual;  // which slices the radial menu has, a bit for each RadialAction
    int key_slots[9] = {30, 31, 32, 33, 34, 35, 36, 37, 38};  // the hotbar's; not saved
    bool first_steps = true;        // the list of controls that greets you in your first world; off once you closed it
    bool vr_keyboard = true;        // the left stick's click opens SteamVR's keyboard in menus, and with the right grip, chat
    // Hold the trigger to charge a move (a sword's thrust, a spear or bomb
    // throw, a staff's cast), then swing or throw to let it go.
    bool swing_releases_charge = true;
    // A spear, a bomb and the like leave your hand the way and as fast as you
    // threw them. Needs the server plugin.
    bool throw_by_hand = true;
    float throw_strength = 1.0f;  // how hard your throws count
    bool hand_craft = true;       // weapons are made by hand at the Blacksmith's Anvil (needs the plugin)
    bool grab_blocks = true;      // a grip at a door, chest, lever or plant uses it (needs the plugin)
    bool catch_thrown = true;     // an empty hand's grip grabs what flies past it
    bool parry = true;            // moving your weapon or shield into a blow stops it
    bool show_hands_to_others = true;  // other players see your arms move (needs the plugin)
    bool back_arrows = true;      // the trigger over your shoulder takes an arrow, with a bow out
    bool trigger_strikes = true;  // a pull of the trigger strikes at once with a weapon; held on, it charges
    // Raising your other hand in front of you with a shield there blocks.
    bool raise_shield = true;
    // While Hytale blocks, your shield faces ahead and your weapon crosses in
    // front of you, however your wrist holds them.
    bool guard_pose = true;
    // A bow shoots as hard as you pulled it the moment you let go, instead of
    // once Hytale has counted its 1.2 seconds. Needs the server plugin.
    bool quick_bow = true;
    // Pointing a crossbow at the floor for a moment reloads it (Ability 4),
    // the way a real one is cocked with its front on the ground. Not while crouching.
    bool crossbow_floor_reload = true;
    // So does taking its string at the yellow spot with your other hand's
    // trigger and pulling it back.
    bool crossbow_string_reload = true;
    bool eat_by_hand = true;      // food brought to your mouth is eaten (needs the plugin); the use trigger always eats
    // A spyglass raised to your eye zooms by this much, as Hytale's zoom does.
    bool raise_spyglass = true;
    float spyglass_zoom = 4.0f;

    // Menu
    int menu_key = scancode::F6;
    float menu_scale = 1.0f;
};

void clamp(Settings& s);
Settings parse_settings(const std::string& text);
std::string format_settings(const Settings& s);

}  // namespace hvr
