#include "vr_runtime.h"

#include <windows.h>

#include <openvr.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "../core/action_aim.h"
#include "../core/anvil.h"
#include "../core/anvil_panel.h"
#include "../core/backpack.h"
#include "../core/bow_draw.h"
#include "../core/crossbow_string.h"
#include "../core/comfort.h"
#include "../core/wall_fade.h"
#include "../core/wrist.h"
#include "../core/controls.h"
#include "../core/item_fixes.h"
#include "../core/item_shape.h"
#include "../core/damage_buzz.h"
#include "../core/hands_on.h"
#include "../core/held_map.h"
#include "../core/map_controls.h"
#include "../core/held_moves.h"
#include "../core/guard_pose.h"
#include "../core/body_gear.h"
#include "../core/body_grab.h"
#include "../core/throw_arm.h"
#include "../core/hotbar.h"
#include "../core/hotbar_view.h"
#include "../core/offhand.h"
#include "../core/oar_mesh.h"
#include "../core/radial.h"
#include "../core/rowing.h"
#include "../core/release.h"
#include "../core/room_walk.h"
#include "../core/stereo_math.h"
#include "../core/text_entry.h"
#include "../core/talk_button.h"
#include "../core/teleport.h"
#include "../core/trigger_attack.h"
#include "../core/first_steps.h"
#include "../core/fists.h"
#include "../core/hand_moves.h"
#include "../core/glider.h"
#include "../core/two_hands.h"
#include "../core/view_cover.h"
#include "app.h"
#include "avatar.h"
#include "eye_shot.h"
#include "gl_api.h"
#include "gl_hooks.h"
#include "input.h"
#include "item_models.h"
#include "log.h"
#include "net_hooks.h"
#include "plugin_bridge.h"
#include "sdl_hooks.h"
#include "stereo.h"
#include "vr_scene.h"

namespace hvr::session {
namespace {

std::atomic<State> g_state{State::Off};
std::atomic<bool> g_stop_requested{false};
std::atomic<bool> g_gl_ready{false};
std::atomic<int> g_eye_pixels{0};
std::mutex g_text_mutex;
std::string g_status = "VR is off";
std::string g_headset;
HANDLE g_worker = nullptr;

// Render thread
Scene g_scene;
EyeTarget g_eyes[2];
SceneView g_view;
bool g_screen_placed = false;
std::atomic<bool> g_recenter{false};
std::atomic<bool> g_menu_button{false};
// Lining up the held item: the item goes back in front of your face, you put
// your hand where it is and squeeze a grip, and that's remembered.
::vr::TrackedDevicePose_t g_poses[::vr::k_unMaxTrackedDeviceCount];
Mat4 g_hmd;
bool g_hmd_valid = false;
LARGE_INTEGER g_last_frame{};
MotionAccumulator g_look;
float g_scroll = 0;
bool g_was_hovering = false;
bool g_pointer_was_active = false;
float g_last_warp_x = -1, g_last_warp_y = -1;
// The laser's spot on the screen, steadied: small hand tremor is smoothed
// out, quick moves go straight through, and it holds still for a moment as
// you pull the trigger so clicks land where you aimed.
float g_steady_u = -1, g_steady_v = -1;
float g_click_hold = 0;
FrameContext g_context;  // from begin_frame, used at the end of the frame

// World view
bool g_world_frame = false;     // the headset is showing the world (not the big screen)
// Which of the last 32 frames drew the world. The headset shows the world once
// a third of them did and goes back to the big screen once none did, so
// frames that come and go while chunks load don't flicker.
uint32_t g_world_history = 0;
GLuint g_last_world_texture[2] = {};
Screen g_cinema_screen;
Screen g_hud_panel;
MapWatch g_map;  // whether Hytale's map screen is open
MapControls g_map_controls;
Mat4 g_map_view;            // from chunks to where they are on the map
bool g_map_view_known = false;
bool g_hud_placed = false;
bool g_world_aligned = false;   // yaw offset and neutral spot are set
float g_yaw_offset = 0;         // Hytale yaw = headset yaw + this
Vec3 g_neutral;                 // headset spot that maps to Hytale's camera
MouseFollower g_follower;
RoomWalker g_walker;
RoomWalker::Out g_room_steps;  // the keys that walk your character after your head
bool g_stick_moving = false;
// Room-scale: where the view sits relative to the character (horizontal,
// world units), and the world spot it's locked to while you walk in your room.
Vec3 g_body_offset;
Vec3 g_room_anchor;
bool g_room_locked = false;
Vec3 g_shown_offset;           // what the view was last set to sit off Hytale's camera, unlocked
float g_turned_yaw = 0;        // g_yaw_offset when the view was last set
bool g_world_latched = false;  // a world is loaded and playing (mouse look seen)
std::atomic<bool> g_force_world{false};
Vec3 g_jump_check;
bool g_have_jump_check = false;
float g_frame_dt = 0.011f;
int g_non_world_frames = 0;
bool g_snap_armed = true;
bool g_flick_armed = true;  // right stick up/down picks the hotbar slot in the world
int g_world_frames = 0;

struct Actions {
    ::vr::VRActionSetHandle_t set = 0;
    ::vr::VRActionHandle_t hand[2] = {}, haptic[2] = {};
    ::vr::VRActionHandle_t move = 0, look = 0, primary = 0, secondary = 0, jump = 0, back = 0, inventory = 0,
                         vr_menu = 0, crouch = 0, sprint = 0, hotbar_next = 0, recenter = 0;
    bool ready = false;
} g_actions;

struct Pressed {
    bool down = false, pressed = false;
};

void set_status(const std::string& text) {
    std::lock_guard lock(g_text_mutex);
    g_status = text;
}

std::string utf8_path(const std::wstring& path) { return narrow(path); }

void load_actions() {
    ::vr::IVRInput* in = ::vr::VRInput();
    if (!in) return;
    const std::string manifest = utf8_path(installed_file(L"actions.json"));
    const ::vr::EVRInputError error = in->SetActionManifestPath(manifest.c_str());
    if (error != ::vr::VRInputError_None) {
        logf("SteamVR rejected the action manifest %s (%d)", manifest.c_str(), static_cast<int>(error));
        return;
    }
    auto action = [&](const char* name) {
        ::vr::VRActionHandle_t handle = ::vr::k_ulInvalidActionHandle;
        in->GetActionHandle(name, &handle);
        return handle;
    };
    in->GetActionSetHandle("/actions/main", &g_actions.set);
    g_actions.hand[0] = action("/actions/main/in/hand_left");
    g_actions.hand[1] = action("/actions/main/in/hand_right");
    g_actions.haptic[0] = action("/actions/main/out/haptic_left");
    g_actions.haptic[1] = action("/actions/main/out/haptic_right");
    g_actions.move = action("/actions/main/in/move");
    g_actions.look = action("/actions/main/in/look");
    g_actions.primary = action("/actions/main/in/primary");
    g_actions.secondary = action("/actions/main/in/secondary");
    g_actions.jump = action("/actions/main/in/jump");
    g_actions.back = action("/actions/main/in/back");
    g_actions.inventory = action("/actions/main/in/inventory");
    g_actions.vr_menu = action("/actions/main/in/vr_menu");
    g_actions.crouch = action("/actions/main/in/crouch");
    g_actions.sprint = action("/actions/main/in/sprint");
    g_actions.hotbar_next = action("/actions/main/in/hotbar_next");
    g_actions.recenter = action("/actions/main/in/recenter");
    g_actions.ready = true;
}

DWORD WINAPI start_worker(void*) {
    const std::wstring dll = installed_file(L"openvr_api.dll");
    if (!LoadLibraryExW(dll.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH)) {
        set_status("openvr_api.dll is missing. Run Install.bat again.");
        logf("Could not load %ls (%lu)", dll.c_str(), GetLastError());
        g_state = State::Failed;
        return 0;
    }
    if (!::vr::VR_IsRuntimeInstalled()) {
        set_status("SteamVR isn't installed. Install it from Steam, then try again.");
        g_state = State::Failed;
        return 0;
    }
    set_status("Starting SteamVR...");
    ::vr::EVRInitError error = ::vr::VRInitError_None;
    ::vr::VR_Init(&error, ::vr::VRApplication_Scene);
    if (error != ::vr::VRInitError_None) {
        const std::string text = ::vr::VR_GetVRInitErrorAsEnglishDescription(error);
        set_status("SteamVR didn't start: " + text);
        logf("VR_Init failed: %s", text.c_str());
        g_state = State::Failed;
        return 0;
    }
    if (g_stop_requested) {
        ::vr::VR_Shutdown();
        g_state = State::Off;
        set_status("VR is off");
        return 0;
    }
    load_actions();
    char model[128] = {};
    ::vr::VRSystem()->GetStringTrackedDeviceProperty(::vr::k_unTrackedDeviceIndex_Hmd, ::vr::Prop_ModelNumber_String, model,
                                                   sizeof(model));
    {
        std::lock_guard lock(g_text_mutex);
        g_headset = model;
    }
    logf("SteamVR started with %s", model);
    set_status("Hytale is on the big screen. Point at it to use the mouse.");
    g_screen_placed = false;
    g_state = State::Running;
    return 0;
}

// The controllers' radial menu (see RadialMenu).
RadialMenu g_radial;
// Its second level: what's in the utility slots, and putting that away.
StickRadial g_offhand_radial;
bool g_offhand_closing = false;  // it just closed, and what closed it is still held
OffhandSlots g_offhand;  // as the server plugin last said
HotbarItems g_hotbar;    // likewise
std::string g_carried_items[kOffhandSlot + 1];  // how each hotbar slot's item is drawn, then the off hand's, as the plugin describes it; "{}" for none
Stacks g_stacks;       // likewise
std::atomic<uint64_t> g_open_chat{0};  // asked for from the VR menu: open it if you're playing by then (0 = no)
// A key pressed from the radial menu, held for at least this long.
struct RadialKey {
    int key = 0;
    int frames = 0;
    float seconds = 0;
    bool until_pick = false;  // or until a trigger has been pulled and let go, for Hytale's own wheel
    bool pulled = false;
} g_radial_key;

// Typing with SteamVR's keyboard (render thread).
TypingMode g_typing;
TypeQueue g_type_queue;
bool g_searching = false;     // the keyboard is up for the backpack's search, not for Hytale
std::string g_search_text;
uint64_t g_keyboard_id = 0;  // goes with each opening, so a late event from the last one isn't taken for this one's

void close_keyboard(const char* why) {
    if (!g_typing.up) return;
    g_typing.close();
    if (::vr::VROverlay()) ::vr::VROverlay()->HideKeyboard();
    logf("Keyboard closed (%s)", why);
}

void forget_quick_bow();

// Render thread: tears the session down.
void shutdown_now() {
    forget_quick_bow();
    close_keyboard("VR is stopping");
    g_type_queue.clear(sdl::inject_key);
    g_typing = TypingMode{};
    g_radial = RadialMenu{};
    g_offhand_radial = {};
    g_radial_key = RadialKey{};
    g_open_chat = 0;
    sdl::set_keep_focus(false);
    sdl::stop_pointing();
    input::release_all();
    stereo::disable();
    g_world_frame = false;
    g_world_history = 0;
    g_last_world_texture[0] = g_last_world_texture[1] = 0;
    g_world_aligned = false;
    g_hud_placed = false;
    for (EyeTarget& eye : g_eyes) eye.destroy();
    g_scene.destroy();
    g_gl_ready = false;
    g_actions = Actions{};
    ::vr::VR_Shutdown();
    set_vsync_override(false);
    g_state = State::Off;
    g_stop_requested = false;
    set_status("VR is off");
    logf("SteamVR session ended");
}

Pressed read_button(::vr::VRActionHandle_t action) {
    ::vr::InputDigitalActionData_t data{};
    Pressed result;
    if (action && ::vr::VRInput()->GetDigitalActionData(action, &data, sizeof(data), ::vr::k_ulInvalidInputValueHandle) ==
                      ::vr::VRInputError_None && data.bActive) {
        result.down = data.bState;
        result.pressed = data.bState && data.bChanged;
    }
    return result;
}

// The buttons that belong to your backpack while it's open: both triggers, both
// grips and B. Each does nothing else until it's let go after that, too.
constexpr int kPackButtons = 5;
bool g_pack_has[kPackButtons] = {};

::vr::VRActionHandle_t pack_action(int i) {
    const ::vr::VRActionHandle_t actions[kPackButtons] = {g_actions.crouch, g_actions.hotbar_next, g_actions.secondary,
                                                          g_actions.primary, g_actions.back};
    return actions[i];
}

Pressed boolean(::vr::VRActionHandle_t action) {
    for (int i = 0; i < kPackButtons; ++i)
        if (g_pack_has[i] && pack_action(i) == action) return {};
    return read_button(action);
}

void stick(::vr::VRActionHandle_t action, float& x, float& y) {
    ::vr::InputAnalogActionData_t data{};
    x = y = 0;
    if (action && ::vr::VRInput()->GetAnalogActionData(action, &data, sizeof(data), ::vr::k_ulInvalidInputValueHandle) ==
                      ::vr::VRInputError_None && data.bActive) {
        x = data.x;
        y = data.y;
    }
}

// Every vibration goes through here, so the strength setting covers them all.
void haptic(const Settings& s, int hand, float seconds, float frequency, float amplitude) {
    amplitude = std::fmin(1.0f, amplitude * s.haptics);
    if (amplitude <= 0 || !g_actions.haptic[hand]) return;
    ::vr::VRInput()->TriggerHapticVibrationAction(g_actions.haptic[hand], 0, seconds, frequency, amplitude,
                                                ::vr::k_ulInvalidInputValueHandle);
}

float g_hand_speed[2] = {};  // meters per second, this frame
Vec3 g_hand_velocity[2];      // meters per second, standing space, this frame

// The Hytale VR server plugin, when it's installed on the world you're in. It
// lands swings where your hand is, without Hytale's click and swing animation.
PluginBridge& plugin() {
    static PluginBridge* bridge = new PluginBridge("hytale-vr", 4 * 1024 * 1024);  // never torn down inside DllMain
    return *bridge;
}
std::atomic<bool> g_plugin_connected{false};
std::string g_plugin_release;  // from its HELLO, under g_text_mutex
bool g_plugin_click = false;  // the plugin asked for Hytale's own attack (a weapon is held)
// What your hand will interact with: how far along its ray, from the plugin,
// and what kind of item is held ("weapon", "tool", "bow", "food", "block",
// "item" or "none").
float g_aim_distance = -1;
uint64_t g_aim_at = 0, g_aim_asked = 0;
std::string g_held_kind = "none";
// What your character is doing, from the plugin along with the held kind.
bool g_mounted = false, g_gliding = false, g_shield_ready = false;
bool g_oars_hidden = false;  // Hytale's own, by the plugin
int g_oars_told = -1;        // 1 once the plugin was told the mod draws them
bool g_hytale_crouched = false, g_creative = false;
bool g_can_reload = false, g_unloaded = false;  // a crossbow with room for arrows, and with none loaded
bool g_reload_started = false;  // a crossbow's reload was pressed since its string last moved
HeldState g_held;  // all of the plugin's latest answer
DamageBuzz g_damage;
float g_hurt = 0;  // 0..1: a hit the controllers have yet to buzz for
FoodUse g_food;
Morsel g_morsel;  // the food in your hand, as last drawn
HandsOn g_hands_on;
bool g_stand_to_eat = false;  // Hytale places food instead of eating it while crouched
bool g_crouch_key = false;    // the crouch key is held
float g_scope = 0;  // 0..1: how far a spyglass is up to your eye (eased)
float g_zoom = 1;   // how far that zooms the view now (1 = not at all)
// From the plugin: where Hytale's camera should look (its own axes) to hit
// the middle of what the hand's ray reaches.
Vec3 g_aim_look;
bool g_aim_look_valid = false;
// The action ray each unanswered AIM asked along (standing space), oldest
// first, and the one the latest answer is for. An answer is only used while
// your hand still points about the same way: a fast turn would otherwise drag
// the camera to where it pointed a moment ago.
struct AimAsk {
    Vec3 along;              // the hand's ray, standing space
    Vec3 origin, direction;  // the same as sent: from Hytale's eye, in its axes
};
std::deque<AimAsk> g_aim_asks;
Vec3 g_aim_answer_along{0, 0, -1};
// From the plugin, after a weapon swing: where Hytale's camera should look
// (its own axes) to hit the mob the blade passed through.
Vec3 g_swing_look;
bool g_swing_look_valid = false;
uint64_t g_swing_look_at = 0;
// When a weapon swing with its blade's path went out, until the plugin
// answers. An older plugin drops that message without a word, so the swing
// falls back to Hytale's own click after a moment.
uint64_t g_swing_sent_at = 0;
// Hytale's interactions go along its camera, so while you use something the
// camera turns to what your hand points at, and the click waits for it.
struct HandAction {
    bool aiming = false;    // the camera is following the hand's target
    bool ready = false;     // the camera has arrived
    bool pressing = false;  // the buttons are through to Hytale
    bool grab = false;      // it's on a block you grabbed (see HandsOn)
    int waited = 0;         // frames waited for the camera
    float linger = 0;       // seconds it stays on the target after the click
    bool exact = false;     // it has to be right on the target now, else it only leans that way
    Vec3 sent{};            // where the camera was last told to look
    float slack = 0;        // how far off the target still lands, radians
    Vec3 direction{0, 0, -1};  // where the camera should look, standing space
    bool lunge = false;        // a held move goes off, which leaps the way the camera looks
    Vec3 target{0, 0, -1};     // what your hand points at, when direction is only for the leap
} g_act;
float g_signature_for = 0;     // seconds a weapon's own ability may still leap
HeldAim g_held_primary, g_held_use;
// Attacks with the trigger (see trigger_attack.h).
TriggerStrike g_trigger_strike;
StrikeStreak g_strike_streak;
bool g_attack_down = false;          // Hytale has the attack button, as of last frame
float g_attack_held = 0;             // seconds it has been down
uint64_t g_attack_trigger_at = 0;    // when the attack trigger was last down
uint64_t g_swing_clicked_at = 0;     // when a real swing last clicked
bool g_strikes_told = false;         // the plugin says when Hytale strikes
int g_strike_line = 0;               // what it just said: 1 a cut, 2 a stab
bool g_strike_hit = false;           // and that something was hit
float g_light = 1;  // how lit the hands are, following the world's brightness
// A bow draws like a real one: your string hand takes the string at the bow
// (its trigger, on the yellow mark), pulls back, and lets go to shoot.
BowDraw g_bow;
int g_bow_asked = -1;            // what the plugin was last told about quick bows, -1 for nothing
uint64_t g_quick_bow_since = 0;  // when it made them quick, 0 while they aren't
Vec3 g_bow_way{0, 0, -1};  // where it pointed when you let go, standing space
bool g_arrow_rest_known = false;
Vec3 g_arrow_rest;         // where the arrow lies on the bow hand as last drawn, in that controller's frame
Vec3 g_string_at;          // where its string is, in the bow hand's controller's frame
bool g_string_known = false;
// What the triggers do with the held item, for its own animations.
bool g_blocking = false;  // Hytale's use button is held for a block, if what you hold has one
bool g_item_charging = false, g_item_eating = false;
bool g_sprinting = false;
SoftWalk g_soft_walk;
// A quick tap of a trigger still clicks: it's held until Hytale has seen it,
// after the camera has turned to your hand's target.
struct Taps {
    int primary = 0, use = 0;  // frames left to hold each button
} g_taps;  // Toggle sprint: on until you stop moving

WallFade g_wall_fade;  // black while your head is in a block

int g_vignette_frames = 0;  // since the log last said
float g_vignette_most = 0;
float g_vignette = 0;  // eased toward the larger of g_motion and g_carried

// Teleport movement (see TeleportStick): the arcs asked about and not
// answered yet, and the ray of the one shown. A jump sends that same ray, so
// you land where the ring was.
TeleportStick g_teleport;
struct AskedArc {
    int id;
    HandRay ray;
};
std::deque<AskedArc> g_arcs_asked;
HandRay g_arc_ray;
// Until when Hytale's camera may still be moving to where a jump landed.
// Nothing smooths, anchors or learns from its motion meanwhile.
uint64_t g_jump_settles_at = 0;
// Climbing and swimming with your hands (see ClimbHands).
ClimbHands g_climb;
Vec3 g_strokes;             // what your strokes pushed since the last message, standing space
uint64_t g_move_sent_at = 0;
uint64_t g_leapt_at = 0;    // when you last let go of a wall
int g_held_with = -1;       // the hand that g_held_at is for
Vec3 g_held_at;             // where in Hytale's world it took hold
// For the log: how a hold or a swim went.
struct Carried {
    uint64_t since = 0;
    Vec3 from, pushed;
    float off = 0;
} g_hang, g_swum;
GliderSteer g_glider;
GliderSteer::Out g_glide;   // what it says now
KeyBlend g_glide_keys;
// Your hands, water, a glider or a leap carry you: the view goes along with your
// character, and no steps are taken after your head.
bool carried_by_hands() {
    return g_climb.moving() || g_climb.swim || g_gliding || (g_leapt_at && GetTickCount64() - g_leapt_at < 700);
}
bool g_take_seat = false;  // you just got onto something: your head goes over the seat
bool jump_settling() { return GetTickCount64() < g_jump_settles_at; }

// Both hands on a weapon or tool (see two_hand_grip).
bool g_two_hands = false;
int item_hand(const Settings& s);
bool g_dual = false;           // the held item is one in each hand, as Hytale's files say
bool item_in_both() { return g_dual || stereo::offhand_item(); }
float g_thrown_for = 0;        // seconds what you threw stays out of your hand
bool g_throw_refused = false;  // the plugin couldn't throw this one: leave it to Hytale's button
CatchHand g_catch[2];
int g_guard_hand = 1;          // whose weapon or shield last moved

// Things made by hand at the anvil and other benches (see Anvil).
Anvil g_anvil;
struct AnvilPlace {
    bool there = false, metal = false;
    uint64_t heard = 0;
    Vec3 at, front, along;  // in Hytale's world, where its camera is too
    BenchRoom room;
    bool loads = false;
} g_anvil_place;
struct CraftAsk {
    int id;
    Vec3 camera;  // where Hytale's camera was
};
std::deque<CraftAsk> g_craft_asks;

void take_anvil(const AnvilSpot& spot) {
    while (!g_craft_asks.empty() && g_craft_asks.front().id < spot.id) g_craft_asks.pop_front();
    if (g_craft_asks.empty() || g_craft_asks.front().id != spot.id) return;
    const Vec3 asked = g_craft_asks.front().camera;
    g_craft_asks.pop_front();
    g_anvil_place.heard = GetTickCount64();
    g_anvil_place.metal = spot.metal;
    const bool new_one = spot.there && !g_anvil_place.there;
    g_anvil_place.there = spot.there;
    if (!spot.there) return;
    g_anvil_place.room = spot.room, g_anvil_place.loads = spot.loads;
    g_anvil.verb = spot.verb;
    Mat4 view;
    Vec3 look, camera;
    const Vec3 at = asked + spot.at;
    // While you walk, the server's idea of where you are trails the camera, and
    // the anvil would slide about. It doesn't move, so what's known stays.
    const bool still = stereo::engine_camera(view, look, camera) && length(camera - asked) < 0.02f;
    if (!still && !new_one && length(at - g_anvil_place.at) < 0.6f) return;
    g_anvil_place.at = at, g_anvil_place.front = spot.front, g_anvil_place.along = spot.along;
}

// Your inventory as a backpack in front of you (see Backpack).
Backpack g_pack;
PackButton g_pack_button;
bool g_pack_open = false, g_pack_placed = false;
Mat4 g_pack_frame;            // the pack's frame, standing space
float g_pack_yaw = 0;
Vec3 g_pack_grip[2];          // where each hand has hold of the bag, in that frame
Mat4 g_pack_turn[2];          // how what each hand took out sits in it
int g_pack_id = 0;
uint64_t g_pack_opened_at = 0, g_pack_looked_at = 0;
bool g_pack_key = false;      // Hytale's own inventory key is down
int g_pack_key_frames = 0;    // and for how much longer, by itself
// A chest the plugin keeps from Hytale's own screen: since when it waits for the
// pack to open beside it (0 = none does), and whether it's open in the pack.
uint64_t g_chest_waits = 0;
bool g_chest_open = false, g_chest_shut = false;

void poll_plugin(const Settings& s) {
    const bool was = plugin().connected();
    for (const std::string& line : plugin().poll(GetTickCount64())) {
        if (std::string release; read_plugin_release(line, release)) {
            if (const std::string wrong = release_mismatch(HVR_VERSION, release); !wrong.empty()) logf("%s", wrong.c_str());
            const std::lock_guard lock(g_text_mutex);
            g_plugin_release = release;
        }
        if (line.rfind("HIT ", 0) == 0) g_swing_sent_at = 0;
        if (line.rfind("HIT click", 0) == 0) {
            // "HIT click [x y z]": the way to the mob the blade passed through.
            g_plugin_click = true;
            g_swing_look_valid = false;
            if (line.size() > 10) {
                char* end = nullptr;
                const char* at = line.c_str() + 9;
                g_swing_look.x = std::strtof(at, &end);
                g_swing_look.y = std::strtof(end, &end);
                g_swing_look.z = std::strtof(end, &end);
                g_swing_look_valid = length(g_swing_look) > 0.5f;
                g_swing_look_at = GetTickCount64();
            }
            continue;
        }
        if (line.rfind("AIM ", 0) == 0) {
            // "AIM <distance|none> <kind> [<x> <y> <z>]"
            const size_t kind = line.find(' ', 4);
            const std::string distance = line.substr(4, kind == std::string::npos ? std::string::npos : kind - 4);
            g_aim_distance = distance == "none" ? -1.0f : std::strtof(distance.c_str(), nullptr);
            const size_t look = kind == std::string::npos ? std::string::npos : line.find(' ', kind + 1);
            const std::string held = kind == std::string::npos ? "item"
                                     : line.substr(kind + 1, look == std::string::npos ? std::string::npos : look - kind - 1);
            g_aim_look_valid = false;
            if (look != std::string::npos) {
                char* end = nullptr;
                const char* at = line.c_str() + look;
                g_aim_look.x = std::strtof(at, &end);
                g_aim_look.y = std::strtof(end, &end);
                g_aim_look.z = std::strtof(end, &end);
                g_aim_look_valid = length(g_aim_look) > 0.5f;
            }
            const HeldState state = parse_held(held);
            if (state.kind != g_held_kind) {
                logf("Plugin: holding a %s", state.kind.c_str());
                g_throw_refused = false;
            }
            if (state.mounted != g_mounted) logf(state.mounted ? "Plugin: riding" : "Plugin: not riding");
            if (state.gliding != g_gliding) logf(state.gliding ? "Plugin: gliding" : "Plugin: not gliding");
            g_held_kind = state.kind;
            if (state.mounted != g_mounted) {
                // Hytale puts you in the seat, or beside what you rode, within a few
                // frames; the view goes along instead of staying where you stood.
                g_jump_settles_at = GetTickCount64() + 400;
                g_take_seat = state.mounted;
            }
            g_mounted = state.mounted;
            g_gliding = state.gliding;
            g_shield_ready = state.shield;
            g_hytale_crouched = state.crouching;
            g_creative = state.creative;
            g_can_reload = state.reload;
            g_unloaded = state.empty;
            g_held = state;
            g_hurt = std::fmax(g_hurt, g_damage.step(state.health, state.max_health, GetTickCount64()));
            g_aim_at = GetTickCount64();
            if (!g_aim_asks.empty()) {
                const AimAsk& asked = g_aim_asks.front();
                g_aim_answer_along = asked.along;
                if (g_aim_look_valid &&
                    !aim_answer_plausible(g_aim_look, asked.origin, asked.direction, g_aim_distance)) {
                    static int logged = 0;
                    if (logged++ < 5)
                        logf("Plugin: ignored an answer that would turn the camera away from your hand's target");
                    g_aim_look_valid = false;
                    g_aim_distance = -1;
                }
                g_aim_asks.pop_front();
            }
            continue;
        }
        if (line.rfind("HEAD ", 0) == 0) {
            using Answer = WallFade::Answer;
            const std::string said = line.substr(5);
            const bool was_blocked = g_wall_fade.blocked;
            g_wall_fade.answer(said == "block" ? Answer::Block : said == "near" ? Answer::Near : Answer::Clear,
                               GetTickCount64());
            if (g_wall_fade.blocked && !was_blocked) logf("Your head is in a block: fading to black");
            continue;
        }
        // "ITEM <0 main|1 off hand> <json>", and pieces of a mod's model files.
        if (line.rfind("ITEM ", 0) == 0) {
            if (line.size() > 7) items::set_held(line[5] == '1' ? 1 : 0, line.substr(7));
            continue;
        }
        // "CARRY <slot> <json>": the same for a slot of the hotbar, to show it on your body.
        if (line.rfind("CARRY ", 0) == 0) {
            if (line.size() > 8 && line[6] >= '0' && line[6] <= '9') g_carried_items[line[6] - '0'] = line.substr(8);
            continue;
        }
        if (line.rfind("FILE ", 0) == 0) {
            items::take_file(line);
            continue;
        }
        if (line == "PACK chest 1" || line == "PACK chest 0") {
            const bool opened = line.back() == '1';
            g_chest_waits = opened && !g_pack_open ? GetTickCount64() : 0;
            g_chest_shut = !opened && g_chest_open;
            continue;
        }
        if (parse_offhand(line, g_offhand) || parse_hotbar(line, g_hotbar) || parse_stacks(line, g_stacks) || g_pack.take(line)) continue;
        if (AnvilSpot spot; parse_anvil(line, spot)) {
            take_anvil(spot);
            continue;
        }
        if (g_anvil.take(line)) {
            if (line.rfind("WORK item", 0) != 0 && line.rfind("WORK name", 0) != 0 && line.rfind("WORK part", 0) != 0)
                logf("Anvil: %s", line.substr(5, line.find('{') == std::string::npos ? line.size() : line.find('{') - 5).c_str());
            continue;
        }
        if (UseAnswer use; parse_use(line, use)) {
            g_hands_on.take(use, GetTickCount64());
            continue;
        }
        if (line == "ROW hidden" || line == "ROW shown" || line.rfind("ROW error", 0) == 0) {
            const bool hidden = line == "ROW hidden" && g_oars_told == 1;
            if (hidden != g_oars_hidden) logf("Rowing: Hytale's own oars are %s", hidden ? "hidden" : "back");
            g_oars_hidden = hidden;
            continue;
        }
        if (line.rfind("THROWN ", 0) == 0) {
            const std::string went = line.substr(std::min(line.find(' ', 7), line.size() - 1) + 1);
            // Too soon after the last one: it's still in your hand.
            if (went != "thrown") g_thrown_for = 0;
            if (went == "wait") {
                haptic(s, item_hand(s), 0.08f, 50.0f, 0.4f);
            } else if (went != "thrown") {
                logf("Plugin: couldn't throw it from your hand (%s), so Hytale throws it", went.c_str());
                g_throw_refused = true;
            }
            continue;
        }
        if (line.rfind("CATCH ", 0) == 0 && line.size() > 8) {
            if (line.compare(8, 7, "caught ") != 0) {
                if (line.compare(8, 4, "none") != 0) logf("Plugin: %s", line.c_str());
                continue;
            }
            const int hand = line[6] == '0' ? 0 : 1;
            logf("Plugin: %s", line.c_str());
            g_catch[hand].caught = true;
            haptic(s, hand, 0.09f, 120.0f, 1.0f);
            continue;
        }
        if (line == "PARRY") {
            logf("Plugin: parried");
            haptic(s, g_guard_hand, 0.12f, 170.0f, 1.0f);
            haptic(s, 1 - g_guard_hand, 0.06f, 120.0f, g_two_hands ? 1.0f : 0.4f);
            continue;
        }
        // "STRIKE <cut|stab>[ hit]": Hytale's attack went off, and hit something.
        if (line.rfind("STRIKE ", 0) == 0) {
            if (!g_strikes_told) logf("Plugin: says when Hytale strikes");
            g_strikes_told = true;
            g_strike_line = line.rfind("STRIKE stab", 0) == 0 ? 2 : 1;
            if (line.size() > 4 && line.compare(line.size() - 4, 4, " hit") == 0) g_strike_hit = true;
            continue;
        }
        if (line.rfind("BOW ", 0) == 0) {
            const bool quick = line == "BOW quick";
            if (quick != (g_quick_bow_since != 0)) logf(quick ? "Bows are as quick as your pull" : "Bows take their time");
            g_quick_bow_since = quick ? GetTickCount64() : 0;
            continue;
        }
        ArcAnswer arc;
        if (parse_arc(line, arc)) {
            while (!g_arcs_asked.empty() && g_arcs_asked.front().id < arc.id) g_arcs_asked.pop_front();
            if (g_arcs_asked.empty() || g_arcs_asked.front().id != arc.id) continue;
            if (g_teleport.take(arc, GetTickCount64())) g_arc_ray = g_arcs_asked.front().ray;
            g_arcs_asked.pop_front();
            continue;
        }
        MoveAnswer move;
        if (parse_move(line, move)) {
            const bool was_over = g_climb.over;
            if (g_climb.take(move, GetTickCount64())) g_leapt_at = GetTickCount64();
            if (g_climb.over && !was_over) logf("Climbing over a ledge");
            // Up there, the view comes back over your character as after a leap.
            if (!g_climb.over && was_over) g_leapt_at = GetTickCount64();
            continue;
        }
        if (line.rfind("JUMP ", 0) == 0) {
            const bool ok = line.size() > 3 && line.compare(line.size() - 3, 3, " ok") == 0;
            // The camera moves around the time this arrives.
            if (ok) g_jump_settles_at = GetTickCount64() + 400;
            else logf("Plugin: %s", line.c_str());
            if (line.find(" no error") != std::string::npos) g_teleport.jump_failed();
            continue;
        }
        if (line != "HIT miss") logf("Plugin: %s", line.c_str());
    }
    const bool now = plugin().connected();
    if (now != was) logf(now ? "Connected to the Hytale VR server plugin" : "Lost the Hytale VR server plugin");
    g_plugin_connected = now;
    if (now) {
        for (const std::string& ask : items::take_requests()) plugin().send_line(ask);
        const int quick = s.quick_bow;
        if (g_bow_asked != quick && plugin().send_line(quick ? "BOW quick\n" : "BOW own\n")) g_bow_asked = quick;
    }
    if (!now) {
        if (was) {
            items::forget();
            const std::lock_guard lock(g_text_mutex);
            g_plugin_release.clear();
        }
        g_bow_asked = -1, g_quick_bow_since = 0;
        g_strikes_told = false;
        g_held_kind = "none", g_aim_asks.clear();
        g_mounted = g_gliding = g_shield_ready = g_hytale_crouched = g_creative = false;
        g_can_reload = g_unloaded = false;
        g_oars_hidden = false, g_oars_told = -1;
        g_held = {};
        g_damage = DamageBuzz{};
        g_teleport.forget_plugin(), g_arcs_asked.clear();
        g_climb.forget_plugin(), g_strokes = {};
        g_hands_on.forget_plugin();
        if (was) g_anvil.forget(), g_anvil_place = {}, g_craft_asks.clear();
        g_offhand = {};
        g_hotbar = {};
        g_stacks = {};
        for (std::string& item : g_carried_items) item.clear();
    }
}

// On the monitor a bow is Hytale's own again.
void forget_quick_bow() {
    if (g_bow_asked == 1) plugin().send_line("BOW own\n");
    g_bow_asked = -1, g_quick_bow_since = 0;
}

// Whether the plugin's latest aim answer is fresh and was asked along about
// the way the action ray points now (within about 4 degrees).
bool aim_answer_fits(const Vec3& direction) {
    return GetTickCount64() - g_aim_at < 500 && dot(normalize(g_aim_answer_along), normalize(direction)) > 0.9976f;
}

// The hand that holds the item: a bow goes in your other hand, so the item
// hand can draw the string.
int item_hand(const Settings& s) {
    const int main = s.left_handed ? 0 : 1;
    return g_held_kind == "bow" ? 1 - main : main;
}

// Crossbows, guns, the hookshot and the like: pointed where your hand points
// and fired with the trigger, not drawn like a bow.
bool aimed_kind() { return g_held_kind == "crossbow" || g_held_kind == "gun"; }

// Where a hand holds things, in its palm's frame (meters).
Vec3 hold_point(const Settings& s, int hand) {
    const avatar::Model* character = s.character_arms ? avatar::ready() : nullptr;
    if (!character || !character->arms[hand].has_attachment) return {};
    const float* at = character->arms[hand].attachment;
    return Vec3{at[12], at[13], at[14]} * g_view.arm_scale;
}
// The same place, standing space.
Vec3 hand_point(const Settings& s, int hand) {
    return transform_point(g_view.hands[hand].pose * translation(kPalm), hold_point(s, hand));
}

// The line something pointed shoots along, as it's drawn: in the controller's
// frame, or held with both hands, in the room and from the controller.
struct Barrel {
    bool known = false, both = false;
    Vec3 from, way, muzzle;  // muzzle in standing space, for the line to the target
} g_barrel;

// The way a drawn bow's arrow points and where it leaves the bow, standing
// space: as it's drawn, else from hand to hand. False with the hands too close
// together to say.
bool arrow_ray(const Settings& s, int bow_hand, Vec3& from, Vec3& way) {
    const Vec3 grip = hand_point(s, bow_hand), fingers = hand_point(s, 1 - bow_hand);
    from = g_arrow_rest_known ? transform_point(g_view.hands[bow_hand].pose, g_arrow_rest) : grip;
    if (length(grip - fingers) <= 0.08f) return false;
    way = arrow_line(grip, fingers, from);
    return true;
}

// The ray an action goes along, standing space: from the item hand, along
// something pointed, or for a drawn bow through the string hand's pull.
bool action_ray(const Settings& s, bool drawing, Vec3& origin, Vec3& direction) {
    const int hand = item_hand(s);
    const HandView& view = g_view.hands[hand];
    if (!view.valid) return false;
    origin = position_of(view.pose);
    direction = normalize(transform_direction(view.pose, {0, 0, -1}));
    const HandView& string = g_view.hands[1 - hand];
    if (g_held_kind == "bow" && drawing && g_bow.letting_go) {
        direction = g_bow_way;
        if (g_arrow_rest_known) origin = transform_point(view.pose, g_arrow_rest);
    } else if (g_held_kind == "bow" && drawing && string.valid) {
        // Along the arrow as it's drawn: from your fingers past the bow hand.
        arrow_ray(s, hand, origin, direction);
    } else if (g_barrel.known && aimed_kind()) {
        // Along the barrel, however both your hands hold it, not along the
        // controller. The one worked out last frame moves on with your hand.
        if (g_barrel.both) {
            origin = position_of(view.pose) + g_barrel.from;
            direction = g_barrel.way;
        } else {
            origin = transform_point(view.pose, g_barrel.from);
            direction = normalize(transform_direction(view.pose, g_barrel.way));
        }
    }
    return true;
}

// Shots go along the line of the item, so the camera has to be right on it.
bool shoots() { return g_held_kind == "bow" || aimed_kind(); }

// Where Hytale's camera should look to hit what the ray reaches, from the
// plugin's last answer, standing space. That answer is a few frames old: for
// what shoots, it's turned as far as your hands have turned since.
Vec3 aim_look_now(const Vec3& direction) {
    const Vec3 look = normalize(transform_direction(rotation_y(-g_yaw_offset), g_aim_look));
    if (!shoots()) return look;
    return normalize(transform_direction(turn_toward(normalize(g_aim_answer_along), direction), look));
}

// How long the camera stays on the target after a shot, seconds.
constexpr float kLinger = 0.25f;
// The same after breaking, placing or using something.
constexpr float kSettle = 0.1f;
// How near its string your hand takes it, meters.
constexpr float kStringReach = 0.2f;

// Asks the plugin how far the action ray reaches and what's held, often
// enough for the line to follow your hand; twice as often while a trigger is
// held, so a click lands where the hand points now.
void send_aim(const Settings& s, bool drawing, bool urgent) {
    const uint64_t tick = GetTickCount64();
    if (!plugin().connected() || !g_world_frame || tick - g_aim_asked < (urgent ? 40u : 80u)) return;
    Mat4 engine_view;
    Vec3 look, engine_position, origin, direction;
    if (!g_hmd_valid || !stereo::engine_camera(engine_view, look, engine_position) ||
        !action_ray(s, drawing, origin, direction))
        return;
    g_aim_asked = tick;
    const Mat4 turn = rotation_y(g_yaw_offset);
    const Vec3 offset = transform_direction(turn, origin - g_neutral) * s.world_scale + stereo::view_offset();
    const Vec3 axes = transform_direction(turn, direction);
    HandRay ray;
    ray.origin[0] = offset.x, ray.origin[1] = offset.y, ray.origin[2] = offset.z;
    ray.direction[0] = axes.x, ray.direction[1] = axes.y, ray.direction[2] = axes.z;
    const float look_axes[3] = {look.x, look.y, look.z};
    if (plugin().send_line(format_aim_message(ray, look_axes))) {
        // Answers come back in order; drop the oldest if some never do.
        if (g_aim_asks.size() >= 8) g_aim_asks.pop_front();
        g_aim_asks.push_back({direction, offset, axes});
    }
}

// Asks the plugin whether your head is in a block, while it's far enough from
// Hytale's camera (which never is) to be in one.
void send_head(const Settings& s) {
    Mat4 engine_view;
    Vec3 look, engine_position;
    if (!s.wall_fade || !plugin().connected() || !g_world_frame || !g_hmd_valid ||
        !stereo::engine_camera(engine_view, look, engine_position)) {
        g_wall_fade.away = g_wall_fade.blocked = false;
        return;
    }
    const Vec3 offset = transform_direction(rotation_y(g_yaw_offset), position_of(g_hmd) - g_neutral) * s.world_scale +
                        stereo::view_offset();
    // Going over a ledge, your head may brush the edge for a moment.
    if (g_climb.over) {
        g_wall_fade.away = g_wall_fade.blocked = false;
        return;
    }
    if (!g_wall_fade.ask(length(offset), GetTickCount64())) return;
    const float from_eye[3] = {offset.x, offset.y, offset.z}, look_axes[3] = {look.x, look.y, look.z};
    plugin().send_line(format_head_message(from_eye, look_axes));
}

// Tells the plugin where your head and hands are, for the other players to see.
// Every frame or so: it shows them 30 times a second, and older news would
// come out uneven.
void send_body(const Settings& s) {
    static uint64_t sent = 0;
    const uint64_t tick = GetTickCount64();
    Mat4 engine_view;
    Vec3 look, engine_position;
    if (!s.show_hands_to_others || !plugin().connected() ||
        tick - sent < (plugin().remote() ? 30u : 10u) || !g_world_frame || !g_hmd_valid ||
        !stereo::engine_camera(engine_view, look, engine_position))
        return;
    sent = tick;
    const Mat4 turn = rotation_y(g_yaw_offset);
    int hands = 0;
    float numbers[24]{};
    const Vec3 ways[2] = {transform_direction(turn, transform_direction(g_hmd, {0, 0, -1})),
                          transform_direction(turn, transform_direction(g_hmd, {0, 1, 0}))};
    for (int way = 0; way < 2; ++way) {
        float* to = numbers + way * 3;
        to[0] = ways[way].x, to[1] = ways[way].y, to[2] = ways[way].z;
    }
    for (int hand = 0; hand < 2; ++hand) {
        if (!g_view.hands[hand].valid) continue;
        hands |= 1 << hand;
        const Mat4 palm = g_view.hands[hand].pose * translation(kPalm);
        const Vec3 parts[3] = {transform_direction(turn, position_of(palm) - position_of(g_hmd)),
                               transform_direction(turn, transform_direction(palm, {0, 0, -1})),
                               transform_direction(turn, transform_direction(palm, {0, 1, 0}))};
        for (int part = 0; part < 3; ++part) {
            float* to = numbers + 6 + hand * 9 + part * 3;
            to[0] = parts[part].x, to[1] = parts[part].y, to[2] = parts[part].z;
        }
    }
    const float look_axes[3] = {look.x, look.y, look.z};
    plugin().send_line(format_body_message(hands, look_axes, numbers));
}

// Tells the plugin what Hytale may walk you up onto: with the stick anything
// but what you came to use, and after your head in your room nothing. The
// plugin looks around you each time and gives up without hearing this.
void send_steps(const Settings& s) {
    static uint64_t sent = 0;
    static const char* last = "";
    const uint64_t tick = GetTickCount64();
    if (!plugin().connected()) {
        last = "";
        return;
    }
    const char* how = !s.stay_off_benches || !g_world_frame ? "own"
                      : s.room_walk && !s.seated && !g_stick_moving ? "room"
                                                                    : "stick";
    const bool changed = std::strcmp(how, last) != 0;
    if (!changed && (tick - sent < 100 || std::strcmp(how, "own") == 0)) return;
    if (!plugin().send_line(std::string("STEP ") + how + "\n")) return;
    sent = tick;
    last = how;
}

// A palm from the head's neutral position, in world units and Hytale's axes.
Vec3 palm_offset(const Settings& s, int hand) {
    const Vec3 palm = position_of(g_view.hands[hand].pose * translation(kPalm));
    return transform_direction(rotation_y(g_yaw_offset), palm - g_neutral) * s.world_scale;
}

// How far your body is from Hytale's camera, without the steady view.
Vec3 body_offset();

// Says in the log how far a hold or a swim took you.
void log_carried(const Vec3& at, bool holding, bool swimming) {
    const uint64_t now = GetTickCount64();
    if (holding && !g_hang.since) g_hang = {now, at, {}, 0};
    if (swimming && !g_swum.since) {
        g_swum = {now, at, {}, 0};
        logf("Plugin: swimming");
    }
    if (!holding && g_hang.since) {
        const Vec3 went = at - g_hang.from;
        logf("Climbed %.2f across and %.2f up in %.1f s, the view up to %.2f from Hytale's camera",
             std::hypot(went.x, went.z), went.y, (now - g_hang.since) * 0.001f, g_hang.off);
        g_hang = {};
    }
    if (!swimming && g_swum.since) {
        const Vec3 went = at - g_swum.from;
        logf("Plugin: not swimming. Went %.1f across and %.1f up in %.1f s; strokes pushed %.1f across, %.1f up",
             std::hypot(went.x, went.z), went.y, (now - g_swum.since) * 0.001f,
             std::hypot(g_swum.pushed.x, g_swum.pushed.z), g_swum.pushed.y);
        g_swum = {};
    }
}

// Taking hold of blocks and swimming. Runs whatever else the controllers are
// doing, so a menu or the keyboard doesn't drop you off a wall. free: whether
// each grip may take hold. can_start: you're playing, not in a menu or chat.
void move_by_hands(const Settings& s, const bool down[2], const bool free[2], bool can_start, float dt) {
    const uint64_t now = GetTickCount64();
    Mat4 engine_view;
    Vec3 look, engine_position;
    const bool ready = s.controller_input && plugin().connected() && g_world_frame && g_world_aligned && g_hmd_valid &&
                       !g_mounted && !g_gliding && stereo::engine_camera(engine_view, look, engine_position);
    const bool may[2] = {free[0] && can_start && g_view.hands[0].valid, free[1] && can_start && g_view.hands[1].valid};
    const int before = g_climb.holder;
    g_climb.step(down, may, ready && s.climb_mode > 0, now);
    for (int hand = 0; hand < 2; ++hand)
        if (g_climb.took[hand]) haptic(s, hand, 0.05f, 110.0f, 0.7f);
    if (before >= 0 && g_climb.holder < 0) g_leapt_at = now;
    // A hand that has just taken hold, or that you're left hanging on, holds where it is.
    if (g_climb.holder >= 0 && (g_climb.holder != g_held_with || g_climb.took[g_climb.holder]))
        g_held_at = engine_position + stereo::view_offset() + palm_offset(s, g_climb.holder);
    g_held_with = g_climb.holder;
    if (ready) log_carried(engine_position, g_climb.holder >= 0, g_climb.swim);
    if (!ready || (s.climb_mode == 0 && !s.swim_strokes)) {
        g_strokes = {};
        return;
    }
    const Vec3 facing = normalize(transform_direction(g_hmd, {0, 0, -1}));
    if (g_climb.swim && s.swim_strokes && can_start && g_climb.holder < 0) {
        static float buzz[2] = {};
        for (int hand = 0; hand < 2; ++hand) {
            // A hand that's using something, or on a bow, isn't swimming.
            if (!g_view.hands[hand].valid || boolean(hand == 0 ? g_actions.secondary : g_actions.primary).down) continue;
            const Vec3 push = stroke_push(g_hand_velocity[hand], facing, dt);
            g_strokes = g_strokes + push;
            g_swum.pushed = g_swum.pushed + transform_direction(rotation_y(g_yaw_offset), push);
            if ((buzz[hand] -= dt) <= 0 && length(push) > 1.5f * dt) {
                haptic(s, hand, 0.012f, 60.0f, std::clamp(g_hand_speed[hand] * 0.08f, 0.0f, 0.3f));
                buzz[hand] = 0.05f;
            }
        }
    } else {
        g_strokes = {};
    }
    // Often enough to follow your hands while they move you, and now and then
    // otherwise, to know what they could hold. Taking or leaving a hold goes at once.
    const bool busy = g_climb.moving() || g_climb.swim;
    if (before == g_climb.holder && now - g_move_sent_at < (busy ? 28u : 80u)) return;
    g_move_sent_at = now;
    const Mat4 turn = rotation_y(g_yaw_offset);
    float numbers[15]{};
    const auto put = [&](int at, const Vec3& v, float most) {
        numbers[at] = std::clamp(v.x, -most, most);
        numbers[at + 1] = std::clamp(v.y, -most, most);
        numbers[at + 2] = std::clamp(v.z, -most, most);
    };
    put(0, look, 1);
    int hands = 0;
    for (int hand = 0; hand < 2; ++hand) {
        if (!g_view.hands[hand].valid) continue;
        const Vec3 offset = palm_offset(s, hand) + stereo::view_offset();
        if (length(offset) > 3.9f) continue;  // the plugin wouldn't take it
        hands |= 1 << hand;
        put(3 + hand * 3, offset, 4);
    }
    // How fast to go: with the hand that holds on, or, letting go, the way it threw you.
    const int puller = g_climb.holder >= 0 ? g_climb.holder : before;
    if (puller >= 0) {
        Vec3 off;
        if (g_climb.holder >= 0 && g_view.hands[puller].valid) {
            off = g_held_at - palm_offset(s, puller) - engine_position - body_offset();
            // Going over a ledge, the plugin takes you away from the hold.
            if (!g_climb.over) g_hang.off = std::fmax(g_hang.off, length(off));
        }
        put(9, climb_speed(transform_direction(turn, g_hand_velocity[puller]) * s.world_scale, off), 39);
    }
    put(12, transform_direction(turn, g_strokes), 39);
    if (plugin().send_line(format_move_message(g_climb.next_id(), s.climb_mode, g_climb.holder + 1, hands, numbers)))
        g_strokes = {};
}

// The hand whose stick moves you.
const HandView& moving_hand(const Settings& s) { return g_view.hands[s.swap_sticks ? 1 : 0]; }

// Asks where the arc from the moving hand lands, its ray worked out as in
// send_aim, or jumps to where the arc shown now does.
void send_teleport(const Settings& s, bool jump, int id) {
    Mat4 engine_view;
    Vec3 look, engine_position;
    const HandView& hand = moving_hand(s);
    if (!g_hmd_valid || !hand.valid || !stereo::engine_camera(engine_view, look, engine_position)) return;
    const float look_axes[3] = {look.x, look.y, look.z};
    if (jump) {
        if (!plugin().send_line(format_teleport_message(true, id, g_arc_ray, look_axes))) return;
        g_jump_settles_at = GetTickCount64() + 600;
        g_vignette = std::fmax(g_vignette, s.vignette);  // a short dim over the jump, as for a snap turn
        haptic(s, s.swap_sticks ? 1 : 0, 0.03f, 120.0f, 0.5f);
        return;
    }
    const Mat4 turn = rotation_y(g_yaw_offset);
    const Vec3 offset =
        transform_direction(turn, position_of(hand.pose) - g_neutral) * s.world_scale + stereo::view_offset();
    const Vec3 axes = normalize(transform_direction(turn, transform_direction(hand.pose, {0, 0, -1})));
    HandRay ray;
    ray.origin[0] = offset.x, ray.origin[1] = offset.y, ray.origin[2] = offset.z;
    ray.direction[0] = axes.x, ray.direction[1] = axes.y, ray.direction[2] = axes.z;
    if (!plugin().send_line(format_teleport_message(false, id, ray, look_axes))) return;
    if (g_arcs_asked.size() >= 16) g_arcs_asked.pop_front();
    g_arcs_asked.push_back({id, ray});
}

// The arc for this frame: drawn from where the hand is now, as long as the
// plugin found the last one to fly, with the ring where that one landed.
void show_arc(const Settings& s) {
    const HandView& hand = moving_hand(s);
    g_view.arc = g_teleport.showing(GetTickCount64()) && g_hmd_valid && hand.valid;
    if (!g_view.arc) return;
    const float blocks = std::max(s.world_scale, 0.1f);  // per meter
    const Vec3 origin = position_of(hand.pose);
    const Vec3 direction = normalize(transform_direction(hand.pose, {0, 0, -1}));
    const ArcAnswer& arc = g_teleport.answer;
    for (int i = 0; i < SceneView::kArcDots; ++i) {
        const float t = arc.time * static_cast<float>(i + 1) / SceneView::kArcDots;
        g_view.arc_dots[i] = origin + arc_offset(direction, t) * (1.0f / blocks);
    }
    g_view.arc_lands = arc.kind == ArcAnswer::Kind::Land;
    // Back from Hytale's axes to the room: send_teleport's offset, undone.
    g_view.arc_landing = g_neutral + transform_direction(rotation_y(-g_yaw_offset),
                                                         (arc.landing - stereo::view_offset()) * (1.0f / blocks));
    g_view.arc_ring = 0.35f / blocks;
}

// Each hand's grip as the held item was last drawn there, standing space
// (meters): +Z runs up the item from the grip toward its head or blade.
Mat4 g_grip_pose[2];
bool g_grip_pose_valid[2] = {};

// A swing's ray, standing space. along_blade: up the held item from the
// grip, when it's drawn in the hand, for tracing a weapon's sweep. Otherwise
// (and for an empty hand or a tool's hit on a block) where the controller
// points: the item's own axis runs up out of your fist, not at what you hit.
bool swing_ray(int hand, bool along_blade, Vec3& origin, Vec3& direction) {
    if (along_blade && g_grip_pose_valid[hand]) {
        origin = position_of(g_grip_pose[hand]);
        direction = normalize(transform_direction(g_grip_pose[hand], {0, 0, 1}));
        return true;
    }
    const HandView& view = g_view.hands[hand];
    if (!view.valid) return false;
    origin = position_of(view.pose);
    direction = normalize(transform_direction(view.pose, {0, 0, -1}));
    return true;
}

// Sends a swing from the hand to the plugin: where the hand is from Hytale's
// camera (exactly where the view draws it) and where it points, turned into
// Hytale's world axes, plus Hytale's own look direction so the plugin can
// check the axes match. With from, also where the blade was when the swing
// began and how far it reaches (world units), so the plugin can trace its
// path. fist: that hand is empty. False when there's no plugin.
bool send_swing(int hand, float speed, float world_scale, const HandRay* from = nullptr, float reach = 0,
                bool fist = false) {
    Vec3 origin, pointing;
    Mat4 engine_view;
    Vec3 look, engine_position;
    if (!plugin().connected() || !g_hmd_valid || !swing_ray(hand, from != nullptr, origin, pointing) ||
        !stereo::engine_camera(engine_view, look, engine_position))
        return false;
    const Mat4 turn = rotation_y(g_yaw_offset);
    const Vec3 offset = transform_direction(turn, origin - g_neutral) * world_scale + stereo::view_offset();
    const Vec3 direction = transform_direction(turn, pointing);
    HandRay ray;
    ray.origin[0] = offset.x, ray.origin[1] = offset.y, ray.origin[2] = offset.z;
    ray.direction[0] = direction.x, ray.direction[1] = direction.y, ray.direction[2] = direction.z;
    const float look_axes[3] = {look.x, look.y, look.z};
    return plugin().send_line(format_swing_message(hand, ray, speed, look_axes, from, reach, fist));
}

// The blade's ray now, in the same axes send_swing sends: for where a weapon
// swing began.
bool swing_start(int hand, float world_scale, HandRay& ray) {
    Vec3 origin, pointing;
    if (!g_hmd_valid || !swing_ray(hand, true, origin, pointing)) return false;
    const Mat4 turn = rotation_y(g_yaw_offset);
    const Vec3 offset = transform_direction(turn, origin - g_neutral) * world_scale + stereo::view_offset();
    const Vec3 direction = transform_direction(turn, pointing);
    ray.origin[0] = offset.x, ray.origin[1] = offset.y, ray.origin[2] = offset.z;
    ray.direction[0] = direction.x, ray.direction[1] = direction.y, ray.direction[2] = direction.z;
    return true;
}
void take_first_steps(const Settings& s, bool playing, bool stick_moves, bool stick_turns, float dt);
float g_motion = 0;          // 0..1: how hard the stick is moving or smoothly turning you
CarriedMotion g_carried_motion;
float g_carried = 0;         // 0..1: how hard you're moved without the stick (falling, gliding, knockback)

bool hand_pose(int hand, Mat4& pose) {
    g_hand_speed[hand] = 0;
    g_hand_velocity[hand] = {};
    ::vr::InputPoseActionData_t data{};
    if (!g_actions.hand[hand] ||
        ::vr::VRInput()->GetPoseActionDataForNextFrame(g_actions.hand[hand], ::vr::TrackingUniverseStanding, &data,
                                                     sizeof(data), ::vr::k_ulInvalidInputValueHandle) != ::vr::VRInputError_None ||
        !data.bActive || !data.pose.bPoseIsValid)
        return false;
    pose = from_rows34(data.pose.mDeviceToAbsoluteTracking.m);
    const float* v = data.pose.vVelocity.v;
    g_hand_speed[hand] = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    g_hand_velocity[hand] = {v[0], v[1], v[2]};
    return true;
}

Vec3 g_other_at;                // your other hand's place on the item
bool g_other_known = false;
bool g_reload_near = false;     // your other hand is at a crossbow's string, or pulling it
StringPull g_string_pull;       // that hand's trigger on the string
bool g_string_grip = false;     // its grip was squeezed there too, as part of the fist
bool g_two_hand_near = false;  // your other hand is close enough to the handle to take hold
GrabButton g_grab;             // the other hand's grip button

// Swing to hit: a fast flick of the attack hand clicks once. With an item in
// each hand (two daggers), either hand's flick does. A weapon's swing is sent
// once it ends, with where the blade began, so the plugin finds what the
// blade passed through rather than what the hand pointed at.
struct Swing {
    bool armed[2] = {true, true};
    float cooldown[2] = {};
    int click_frames = 0;
    bool pending[2] = {};   // a weapon swing under way, sent when it slows
    float pending_t[2] = {};
    float peak[2] = {};     // its fastest speed
    HandRay from[2];        // where its blade began
} g_swing;

// Held kinds a flick swings: weapons (spears and staffs too, which swing in
// melee), tools, an empty hand, and items whose own click does their work
// (hoes, sickles, shears, a shield's bash). Not a bow (pulling the string
// back would read as a swing), and not a crossbow, gun, thrown item, food,
// block or other item, where a flick would fire, eat or place.
bool clicks_on_swing();
bool swings_to_hit() {
    return g_held_kind == "weapon" || g_held_kind == "spear" || g_held_kind == "staff" || g_held_kind == "tool" ||
           g_held_kind == "none" || clicks_on_swing();
}

// Kinds whose swing is Hytale's own click rather than a hit the plugin works
// out: a hoe tills, a sickle reaps, shears shear, a shield bashes.
bool clicks_on_swing() { return g_held_kind == "farm" || g_held_kind == "shield"; }

// Kinds a trigger strikes with: what a flick swings, and anything else that
// Hytale punches with. Not what's shot, thrown or drilled with.
bool strikes_by_trigger() {
    return swings_to_hit() || g_held_kind == "block" || g_held_kind == "item" || g_held_kind == "food";
}

// Shows an attack made with the trigger: a streak where it goes, and a thump.
// Swinging your arm as you pull the trigger leaves its own streak.
int g_strike_hand = 0;
void show_strike(const Settings& s, int hand, bool stab) {
    g_strike_hand = hand;
    if (g_hand_speed[hand] < s.swing_speed) g_strike_streak.start(stab);
    haptic(s, hand, 0.035f, 130.0f, 0.55f);
}

// Hold the trigger to charge a held move, then swing or throw to let it go
// (see ChargeRelease). For the attack button and the use button (a kunai
// is thrown with use).
ChargeRelease g_charge_primary, g_charge_use;
// A throw lets go along the way your hand was moving, not where it points:
// the camera turns there for the frames before the button goes up.
struct Throw {
    int frames = 0;
    Vec3 direction{0, 0, -1};
} g_throw;
GripChord g_chord;
int g_offhand_key = 0;
int g_offhand_frames = 0;  // frames left to hold the off hand's key
// Takes out what's in this utility slot, or puts it away (-1).
void take_offhand(int slot) {
    logf("Off hand: %s", slot < 0 ? "put away" : g_offhand.names[slot].c_str());
    plugin().send_line("OFFHAND " + std::to_string(slot) + "\n");
}
// Goes to the next item in Hytale's utility slots for your other hand. The
// server plugin does it. Without one it's a short tap on Hytale's key, which
// needs its quick swap (see tune_hytale_settings): otherwise its wheel only
// flashes up.
void switch_offhand() {
    if (!g_offhand.known()) {
        logf("Off hand: pressing Hytale's key (scancode %d), since the server plugin hasn't said what's in its slots",
             g_offhand_key);
        g_offhand_frames = 2;
        return;
    }
    if (const int slot = next_offhand(g_offhand); slot != g_offhand.active) take_offhand(slot);
}

// Crouching in your room: holds Hytale's crouch key, and lifts the view by
// however far Hytale lowers its camera, since your own head already went down.
struct Crouch {
    bool down = false;
    float t = 0;          // seconds since crouching or standing
    float ref_y = 0;      // Hytale's camera height before crouching
    float release_y = 0;  // and when you stood back up
    float peak = 0;       // how far Hytale lowered its camera (world units)
    float lift = 0;       // what the view is lifted by now
} g_crouch;
Vec3 body_offset() { return {g_body_offset.x, g_crouch.lift, g_body_offset.z}; }

// Touching a hotbar slot with the other hand picks it (number keys 1-9).
struct HotbarTouch {
    SlotTouch finger;
    int key = 0;          // the number key being pressed for it
    int press_frames = 0;
    bool hidden = false;  // the hotbar wasn't there last frame
} g_touch;
// Taps the number key of a hotbar slot, from 0.
void press_slot(int slot) {
    if (g_touch.key) input::key(g_touch.key, false);  // sliding across: let go of the last one
    g_touch.key = g_context.settings->key_slots[slot];
    g_touch.press_frames = 3;
}
bool g_hand_hotbar = false;  // a hotbar shows over that hand, the mod's own or a piece of the HUD
bool g_wrist_first = false;  // the wrist display is where the hotbar would be
float g_show_hotbar = 0;  // seconds left to show the hotbar with the VR menu open

Vec3 g_anchor_head{0, 1.6f, 0};
Vec3 g_anchor_forward{0, 0, -1};

void place_screen_now(const Settings& settings) {
    g_anchor_head = position_of(g_hmd);
    g_anchor_forward = transform_direction(g_hmd, {0, 0, -1});
    g_screen_placed = true;
    g_view.screen = place_screen(g_anchor_head, g_anchor_forward, settings.screen_distance, settings.screen_width,
                                 g_scene.screen_aspect(), settings.screen_height);
    g_cinema_screen = g_view.screen;
}

uint64_t g_chat_check_at = 0;  // when to log whether Hytale opened its chat (0 = not waiting)

// Shows SteamVR's keyboard, and opens Hytale's chat for it first if asked to.
// start: what the message begins with.
// at: where to put it, or null for under the screen.
void open_keyboard(const Settings& s, bool chat, const char* start = "", const Mat4* where = nullptr) {
    // Whatever happens, the buttons that asked for it do nothing else.
    g_typing.close();
    ::vr::IVROverlay* overlay = ::vr::VROverlay();
    if (!overlay) return;
    // Minimal: each key comes as it's pressed, since the text shows in Hytale.
    const ::vr::EVROverlayError error = overlay->ShowKeyboard(
        ::vr::k_EGamepadTextInputModeNormal, ::vr::k_EGamepadTextInputLineModeSingleLine,
        ::vr::KeyboardFlag_Minimal | ::vr::KeyboardFlag_ShowArrowKeys, "Hytale", 256, "", ++g_keyboard_id);
    if (error != ::vr::VROverlayError_None) {
        logf("SteamVR couldn't show its keyboard: %s", overlay->GetOverlayErrorNameFromEnum(error));
        return;
    }
    const Mat4 pose = where ? *where : keyboard_pose(position_of(g_hmd), g_view.screen);
    ::vr::HmdMatrix34_t at{};
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 4; ++column) at.m[row][column] = pose.at(row, column);
    overlay->SetKeyboardTransformAbsolute(::vr::TrackingUniverseStanding, &at);
    g_typing.open(chat);
    g_searching = false;
    // Hytale's keys and buttons go up before anything is typed.
    input::release_all();
    if (chat && s.key_chat > 0) g_type_queue.add({{}, s.key_chat});
    if (*start) g_type_queue.add({start, 0, 6});
    g_chat_check_at = chat ? GetTickCount64() + 1000 : 0;
    logf("Keyboard opened%s", chat ? " with chat" : "");
}

// Opens chat to type in: with SteamVR's keyboard, or without it for a real one.
void start_chat(const Settings& s, const char* start = "") {
    if (s.vr_keyboard) {
        open_keyboard(s, true, start);
        return;
    }
    input::release_all();
    if (s.key_chat > 0) g_type_queue.add({{}, s.key_chat});
    if (*start) g_type_queue.add({start, 0, 6});
}

// The radial with what's in the utility slots, or the next one where the
// server plugin can't say.
void open_offhand() {
    if (g_offhand.known()) g_offhand_radial.show();
    else switch_offhand();
}

void radial_pick(const Settings& s, RadialAction action) {
    logf("Radial menu: %s", kRadialLabels[static_cast<int>(action)]);
    const auto press = [](int key, float seconds = 0) { g_radial_key = {key, 4, seconds}; };
    switch (action) {
        case RadialAction::Chat: start_chat(s); break;
        case RadialAction::Command: start_chat(s, "/"); break;
        case RadialAction::Map: press(s.key_map); break;
        // Long enough to read, if the list only shows while the key is down.
        case RadialAction::Players: press(s.key_players, 4.0f); break;
        case RadialAction::Drop: press(s.key_drop); break;
        case RadialAction::OffHand: open_offhand(); break;
        case RadialAction::Creative: press(s.key_creative); break;
        case RadialAction::Voice:
            if (s.key_voice > 0) press(s.key_voice);
            break;
        // Hytale's wheel is up while its key is down; the laser picks from it.
        case RadialAction::Emotes: g_radial_key = {s.key_emotes, 4, 12.0f, true}; break;
        case RadialAction::GameMode: press(s.key_game_mode); break;
        case RadialAction::Screenshot: press(s.key_screenshot); break;
        case RadialAction::Inventory: press(s.key_inventory); break;
    }
}

void keyboard_event(const ::vr::VREvent_t& event) {
    // We only read SteamVR's global events, never an overlay's own queue, so
    // a character that SteamVR sends to both still comes here once.
    const ::vr::VREvent_Keyboard_t& keyboard = event.data.keyboard;
    if (!g_typing.up || !our_keyboard_event(keyboard.uUserValue, keyboard.overlayHandle, g_keyboard_id)) return;
    if (event.eventType != ::vr::VREvent_KeyboardCharInput) {
        close_keyboard(event.eventType == ::vr::VREvent_KeyboardDone ? "done" : "by SteamVR");
        return;
    }
    g_typing.walking = 0;
    for (TypeStep& step : split_char_input(keyboard.cNewInput, sizeof(keyboard.cNewInput))) {
        const int key = step.key;
        if (g_searching) {
            if (key == type_key::Return || key == type_key::Escape) {
                close_keyboard("search");
                return;
            }
            if (key == type_key::Backspace) {
                // A whole letter, however many bytes it has.
                while (!g_search_text.empty() && (static_cast<unsigned char>(g_search_text.back()) & 0xC0) == 0x80) g_search_text.pop_back();
                if (!g_search_text.empty()) g_search_text.pop_back();
            } else if (!key && g_search_text.size() + step.text.size() <= kFindMost) {
                g_search_text += step.text;
            }
            continue;
        }
        g_type_queue.add(std::move(step));
        // Escape leaves the text box, and Enter sends the chat message: a
        // second Enter would only open chat again.
        if (key == type_key::Escape || (key == type_key::Return && g_typing.chat)) {
            close_keyboard(key == type_key::Escape ? "Escape" : "chat sent");
            return;
        }
    }
}

// Forgets anything the controllers were in the middle of, so it doesn't carry
// on when the keyboard closes.
void drop_controller_state() {
    input::release_all();
    sdl::laser_off();
    g_was_hovering = false;
    g_swing.click_frames = 0;
    g_swing.pending[0] = g_swing.pending[1] = false;
    g_charge_primary = g_charge_use = ChargeRelease{};
    g_throw = Throw{};
    g_bow = BowDraw{};
    g_taps = Taps{};
    g_act = HandAction{};
    g_chord = GripChord{};
    g_radial_key = RadialKey{};
    g_touch.key = g_offhand_frames = 0;
    g_plugin_click = g_string_grip = g_crouch_key = g_stand_to_eat = false;
    g_string_pull = StringPull{};
    g_sprinting = g_stick_moving = false;
    g_scroll = 0;
}

// As a radial menu opens: it goes straight ahead of you, wherever the HUD had
// drifted to, and the controllers let go of the rest. Anyone crouching stays down.
void make_way_for_radial(const Settings& s) {
    const bool crouched = g_crouch_key;
    drop_controller_state();
    g_crouch_key = crouched;
    input::key(s.key_crouch, crouched);
    g_hud_placed = false;
}

// Taking things off your body (see BodyGrab).
BodyGrab g_body;
BodyFacing g_body_facing;
float g_drawn_for[2] = {9, 9};  // seconds since each hand took something there

void slots_on_body(const Settings& s, int out[kBodyPlaces]) {
    const int choice[kBodyPlaces] = {s.grab_shoulder, s.grab_other_shoulder, s.grab_hip, s.grab_other_hip};
    body_slots(g_hotbar, choice, out);
}

// down: the grip buttons. free: whether that grip has nothing else in hand.
void grab_off_body(const Settings& s, const bool down[2], const bool free[2], bool can, float dt) {
    if (g_hmd_valid) g_body_facing.step(g_hmd, dt);
    BodyGrab::In in;
    in.main_hand = s.left_handed ? 0 : 1;
    in.hip_drop = s.hip_drop;
    slots_on_body(s, in.slots);
    for (int hand = 0; hand < 2; ++hand) {
        g_drawn_for[hand] += dt;
        in.down[hand] = down[hand], in.free[hand] = free[hand];
        in.valid[hand] = g_view.hands[hand].valid;
        in.at[hand] = on_body(g_hmd, g_body_facing.yaw, position_of(g_view.hands[hand].pose));
        in.speed[hand] = g_hand_speed[hand];
    }
    const BodyGrab::Out out = g_body.step(in, can && s.body_grab && g_hmd_valid, dt);
    for (int hand = 0; hand < 2; ++hand)
        if (out.felt[hand]) haptic(s, hand, 0.015f, 150.0f, 0.3f);
    if (out.place < 0) return;
    g_drawn_for[out.hand] = 0;
    // The grip's tap doesn't interact as well.
    if (out.hand == 1) g_chord = GripChord{};
    const int slot = grab_slot(g_hotbar, in.slots[out.place]);
    constexpr const char* kNames[kBodyPlaces] = {"main shoulder", "other shoulder", "main hip", "other hip"};
    logf("Took hotbar slot %d from the %s", slot + 1, kNames[out.place]);
    if (slot < 0) return;
    press_slot(slot);
    haptic(s, out.hand, 0.05f, 110.0f, 0.7f);
}

// Where a hand touches what's in the pack: the controller's tip, standing space.
Vec3 pack_tip(int hand) { return position_of(g_view.hands[hand].pose); }

void open_pack(const Settings& s, int by_hand) {
    g_pack_open = true;
    g_pack_placed = false;
    g_pack.set_size(s.pack_size);
    g_pack.forget(++g_pack_id);
    g_pack_opened_at = g_pack_looked_at = GetTickCount64();
    plugin().send_line("PACK " + std::to_string(g_pack_id) + " open\n");
    g_pack_yaw = yaw_of(transform_direction(g_hmd, {0, 0, -1}));
    if (by_hand >= 0) {
        // Off your back it comes along by the loop at its top.
        g_pack.holding_bag[by_hand] = true;
        g_pack_grip[by_hand] = Vec3{0, -0.07f, -0.05f} * s.pack_size;
        haptic(s, by_hand, 0.06f, 110.0f, 0.8f);
    } else {
        g_pack_frame = pack_before_you(position_of(g_hmd), g_pack_yaw, g_pack.low(), g_pack.high());
    }
    logf(by_hand >= 0 ? "Backpack: off your back" : "Backpack: open");
}

void close_pack(const char* why) {
    if (!g_pack_open) return;
    if (g_searching) close_keyboard("the backpack closed");
    g_pack_open = g_searching = g_chest_open = g_chest_shut = false;
    g_pack.let_go();
    plugin().send_line("PACK " + std::to_string(++g_pack_id) + " shut\n");
    // A hand still on the move from it isn't swinging at anything.
    for (float& c : g_swing.cooldown) c = std::fmax(c, 0.4f);
    logf("Backpack: closed (%s)", why);
}

// Your backpack: the button and the reach behind you that open it, and your
// hands in it. can: in the world, with nothing else going on. Call before
// anything else reads the controllers' buttons.
void send_asks(const std::vector<Backpack::Ask>& asks) {
    for (const Backpack::Ask& ask : asks) {
        g_pack_id = std::max(g_pack_id, ask.id);
        plugin().send_line("PACK " + std::to_string(ask.id) + " " + ask.text + "\n");
        logf("Backpack: %s", ask.text.c_str());
    }
}

// SteamVR's keyboard for the pack's search, over the pack and facing you.
void open_search(const Settings& s) {
    const Vec3 eye = position_of(g_hmd);
    const Mat4 at = translation(eye + Vec3{-std::sin(g_pack_yaw), 0, -std::cos(g_pack_yaw)} * 0.75f) * rotation_y(g_pack_yaw);
    g_search_text.clear();
    open_keyboard(s, false, "", &at);
    g_searching = g_typing.up;
}

void use_backpack(const Settings& s, bool can, float dt) {
    {
        // The plugin keeps chests from Hytale's own screen only while it hears this.
        static uint64_t said = 0;
        const uint64_t now = GetTickCount64();
        const bool by_hand = s.backpack && s.chest_by_hand && s.controller_input && g_plugin_connected && g_world_frame;
        if (by_hand && now - said > 1000) {
            said = now;
            plugin().send_line("PACK " + std::to_string(g_pack_id) + " chests\n");
        }
        if (g_chest_waits && now - g_chest_waits > 5000) {
            // Something else kept your hands busy all along.
            g_chest_waits = 0;
            plugin().send_line("PACK " + std::to_string(++g_pack_id) + " shut\n");
        }
    }
    can = can && s.backpack && g_plugin_connected && g_hmd_valid;
    const Pressed b = read_button(g_actions.back);
    const PackButton::Out button =
        g_pack_button.step(read_button(g_actions.inventory).down, can && (g_pack_open || !boolean(g_actions.hotbar_next).down), dt);
    g_pack_key = button.key || g_pack_key_frames > 0;
    g_pack_key_frames = std::max(0, g_pack_key_frames - 1);
    const Vec3 eye = position_of(g_hmd);
    if (!g_pack_open) {
        static bool felt[2] = {};
        int from_back = -1;
        for (int hand = 0; hand < 2; ++hand) {
            const Vec3 at = on_body(g_hmd, g_body_facing.yaw, pack_tip(hand));
            const bool there = can && g_body_facing.have && g_view.hands[hand].valid && at_pack_on_back(at) &&
                               body_place(at, s.left_handed ? 0 : 1, s.hip_drop) < 0;
            if (there && !felt[hand]) haptic(s, hand, 0.015f, 150.0f, 0.3f);
            felt[hand] = there;
            if (there && boolean(hand == 0 ? g_actions.crouch : g_actions.hotbar_next).pressed) from_back = hand;
        }
        if (can && (g_chest_waits || button.toggle || from_back >= 0)) {
            g_chest_open = g_chest_waits != 0;
            g_chest_waits = 0;
            open_pack(s, g_chest_open ? -1 : from_back);
        }
    } else {
        const uint64_t now = GetTickCount64();
        const Vec3 middle = transform_point(g_pack_frame, {0, 0.5f * (g_pack.low() + g_pack.high()), 0});
        const Vec3 off = middle - eye;
        const bool held = g_pack.holding_bag[0] || g_pack.holding_bag[1];
        if (!can) {
            close_pack("something else came up");
        } else if (g_chest_shut) {
            close_pack("the chest shut");
        } else if (button.toggle || (b.pressed && !g_searching)) {
            close_pack("the button");
        } else if (g_pack.refused) {
            haptic(s, 0, 0.12f, 50.0f, 0.5f);
            close_pack("the world doesn't allow it");
        } else if (!g_pack.known && now - g_pack_opened_at > 1200) {
            close_pack("no answer; the server plugin may be older than this build");
            g_pack_key_frames = 4;
        } else if (!held && std::sqrt(off.x * off.x + off.z * off.z) > 1.2f) {
            close_pack("you walked off");
        }
    }
    if (g_pack_open) {
        g_pack.set_size(s.pack_size);
        const Mat4 to_pack = inverse_rigid(g_pack_frame);
        Backpack::Hand hands[2];
        for (int hand = 0; hand < 2; ++hand) {
            hands[hand].valid = g_view.hands[hand].valid;
            hands[hand].grip = read_button(hand == 0 ? g_actions.crouch : g_actions.hotbar_next).down;
            hands[hand].trigger = read_button(hand == 0 ? g_actions.secondary : g_actions.primary).down;
            hands[hand].tip = transform_point(to_pack, pack_tip(hand));
        }
        const bool held[2] = {g_pack.holding_bag[0], g_pack.holding_bag[1]};
        if (g_pack.known && !g_pack_placed) {
            // Now that it's known how many rows there are.
            g_pack_placed = true;
            if (!held[0] && !held[1]) g_pack_frame = pack_before_you(eye, g_pack_yaw, g_pack.low(), g_pack.high());
        }
        Backpack::Out out;
        if (g_searching) {
            std::vector<Backpack::Ask> asks;
            int id = g_pack_id;
            g_pack.find(g_search_text, id, asks);
            send_asks(asks);
            g_pack.wait_for_buttons();
            g_searching = g_typing.up;
        } else {
            out = g_pack.step(hands, g_pack_id, dt);
        }
        if (out.find) open_search(s);
        if (out.close) {
            close_pack("its sign");
            return;
        }
        for (const Backpack::Move& m : out.moves) {
            g_pack_id = std::max(g_pack_id, m.id);
            char line[96];
            if (m.to.slot < 0)
                std::snprintf(line, sizeof(line), "PACK %d drop %d %d %d %d\n", m.id, m.from.section, m.from.slot, m.count, m.key);
            else
                std::snprintf(line, sizeof(line), "PACK %d move %d %d %d %d %d %d\n", m.id, m.from.section, m.from.slot,
                              m.count, m.to.section, m.to.slot, m.key);
            plugin().send_line(line);
            logf("Backpack: %d of %d/%d to %d/%d", m.count, m.from.section, m.from.slot, m.to.section, m.to.slot);
        }
        send_asks(out.asks);
        for (int hand = 0; hand < 2; ++hand) {
            if (out.took[hand]) {
                const Pocket* from = g_pack.find(g_pack.carry[hand].from);
                const Mat4 turn = inverse_rigid(g_view.hands[hand].pose) * g_pack_frame * (from ? from->turn : Mat4{});
                g_pack_turn[hand] = translation(position_of(turn) * -1.0f) * turn;
            }
            if (out.grabbed_bag[hand]) g_pack_grip[hand] = hands[hand].tip;
            if (out.refused[hand]) haptic(s, hand, 0.12f, 50.0f, 0.5f);
            else if (out.took[hand] || out.grabbed_bag[hand] || out.pressed[hand]) haptic(s, hand, 0.03f, 140.0f, 0.6f);
            else if (out.put[hand]) haptic(s, hand, 0.04f, 110.0f, 0.7f);
            else if (out.threw[hand]) haptic(s, hand, 0.06f, 90.0f, 0.7f);
            else if (out.back[hand] || out.over[hand]) haptic(s, hand, 0.01f, 180.0f, 0.25f);
            if (g_pack.holding_bag[hand] && g_view.hands[hand].valid && !(hand == 1 && g_pack.holding_bag[0])) {
                g_pack_frame = pack_in_hand(pack_tip(hand), g_pack_grip[hand], eye, g_pack_yaw);
                g_pack_yaw = yaw_of(transform_direction(g_pack_frame, {0, 0, -1}));
            }
        }
        // Let go of behind you or out of reach, it comes to stand in front of you.
        if ((held[0] || held[1]) && !g_pack.holding_bag[0] && !g_pack.holding_bag[1]) {
            const Vec3 off = position_of(g_pack_frame) - eye, ahead = transform_direction(g_hmd, {0, 0, -1});
            const float yaw = yaw_of(ahead);
            if (length(Vec3{off.x, 0, off.z}) > 0.8f || std::fabs(off.y) > 1.1f ||
                off.x * -std::sin(yaw) + off.z * -std::cos(yaw) < 0.1f) {
                g_pack_yaw = yaw;
                g_pack_frame = pack_before_you(eye, yaw, g_pack.low(), g_pack.high());
            }
        }
        const uint64_t now = GetTickCount64();
        if (now - g_pack_looked_at > 150) {
            g_pack_looked_at = now;
            plugin().send_line("PACK " + std::to_string(g_pack_id) + " look\n");
        }
    }
    for (int i = 0; i < kPackButtons; ++i)
        g_pack_has[i] = g_pack_open || (g_pack_has[i] && read_button(pack_action(i)).down);
}

// What your hands do elsewhere waits while they're in the pack.
Settings while_packing(Settings s) {
    s.swing_to_hit = s.both_fists = s.eat_by_hand = s.raise_shield = s.raise_spyglass = s.parry = false;
    s.crossbow_floor_reload = s.touch_hotbar = false;
    return s;
}

// Something in standing space as the plugin takes it: from Hytale's camera,
// in Hytale's world axes. False without a camera to go by.
bool plugin_axes(const Settings& s, const Vec3& origin, const Vec3& way, HandRay& ray, float look_axes[3]) {
    Mat4 engine_view;
    Vec3 look, engine_position;
    if (!plugin().connected() || !g_world_frame || !g_hmd_valid ||
        !stereo::engine_camera(engine_view, look, engine_position))
        return false;
    const Mat4 turn = rotation_y(g_yaw_offset);
    const Vec3 offset = transform_direction(turn, origin - g_neutral) * s.world_scale + stereo::view_offset();
    const Vec3 direction = transform_direction(turn, way);
    ray.origin[0] = offset.x, ray.origin[1] = offset.y, ray.origin[2] = offset.z;
    ray.direction[0] = direction.x, ray.direction[1] = direction.y, ray.direction[2] = direction.z;
    look_axes[0] = look.x, look_axes[1] = look.y, look_axes[2] = look.z;
    return true;
}

// Using blocks by grabbing them (see HandsOn). free: whether that grip has
// nothing else to take hold of. Asks the plugin what your hands are at.
void grab_blocks(const Settings& s, const bool down[2], const bool free[2], bool can) {
    static uint64_t sent = 0;
    static int id = 0;
    const uint64_t now = GetTickCount64();
    can = can && s.grab_blocks && g_plugin_connected && g_hmd_valid;
    bool may[2];
    for (int hand = 0; hand < 2; ++hand)
        // Over your shoulder is where your things hang, whatever is behind you.
        may[hand] = free[hand] && g_view.hands[hand].valid &&
                    !is_shoulder(body_place(on_body(g_hmd, g_body_facing.yaw, position_of(g_view.hands[hand].pose)),
                                            s.left_handed ? 0 : 1, s.hip_drop));
    const HandsOn::Out out = g_hands_on.step(down, may, can, now);
    for (int hand = 0; hand < 2; ++hand) {
        // Not for every flower a hand brushes past.
        if (out.came[hand] && g_hand_speed[hand] < 1.0f) haptic(s, hand, 0.012f, 160.0f, 0.2f);
        if (!out.took[hand]) continue;
        haptic(s, hand, 0.05f, 110.0f, 0.7f);
        logf("Grabbed the block at your %s hand", hand == 0 ? "left" : "right");
    }
    if (!can || now - sent < (g_hands_on.hand >= 0 ? 40u : 80u)) return;
    int hands = 0;
    float palms[2][3] = {}, look[3] = {};
    for (int hand = 0; hand < 2; ++hand) {
        HandRay ray;
        if (!g_view.hands[hand].valid || !plugin_axes(s, hand_point(s, hand), {0, 0, -1}, ray, look)) continue;
        // The plugin wouldn't take a hand further off.
        if (std::fabs(ray.origin[0]) > 3.9f || std::fabs(ray.origin[1]) > 3.9f || std::fabs(ray.origin[2]) > 3.9f)
            continue;
        hands |= 1 << hand;
        std::copy(ray.origin, ray.origin + 3, palms[hand]);
    }
    if (!hands) return;
    sent = now;
    plugin().send_line(format_use_message(++id, hands, look, palms));
}

// The anvil's frame in standing space, blocks to meters. False when there's none near.
bool anvil_in_room(const Settings& s, Mat4& frame, int& side) {
    Mat4 engine_view;
    Vec3 look, engine_position;
    if (!g_anvil_place.there || GetTickCount64() - g_anvil_place.heard > 2000 ||
        !stereo::engine_camera(engine_view, look, engine_position))
        return false;
    const float meters = 1 / std::max(s.world_scale, 0.1f);
    frame = translation(g_neutral) * rotation_y(-g_yaw_offset) * scale({meters, meters, meters}) *
            translation((engine_position + stereo::view_offset()) * -1.0f) *
            anvil_frame(g_anvil_place.at, g_anvil_place.front, g_anvil_place.along, side);
    return true;
}

// Where a hammer's head is, or would be, in a hand, standing space.
Vec3 hammer_head(const Settings& s, int hand);
bool holds_hammer(int hand);

// The button that goes back in menus goes back at a bench you're working at, and
// then isn't Hytale's Escape until it's let go.
bool g_back_pressed = false, g_back_taken = false;
void take_back_button(const Settings& s, bool playing) {
    const Pressed b = read_button(g_actions.back);
    // With the right grip held it's one of Hytale's abilities.
    playing = playing && !boolean(g_actions.hotbar_next).down;
    if (!b.down) g_back_taken = false;
    g_back_pressed = b.pressed && playing && s.hand_craft && g_plugin_connected && g_anvil.stage != Anvil::Stage::Idle && g_anvil.can_go_back();
    if (g_back_pressed) g_back_taken = true;
}

// Making things at a bench. free: whether that grip has nothing else to
// take hold of. playing: in the world, not in a menu.
void craft_by_hand(const Settings& s, const bool down[2], const bool free[2], bool playing, float dt) {
    static uint64_t asked = 0;
    static int id = 0;
    const uint64_t now = GetTickCount64();
    const auto tell = [&](const char* step, int choice) {
        HandRay ray;
        float look[3];
        if (!plugin_axes(s, g_neutral, {0, 0, -1}, ray, look)) return false;
        return plugin().send_line(format_craft_message(++id, step, choice, look));
    };
    if (!s.hand_craft) {
        // Told so once, the plugin lets Hytale's own menu open again.
        if (g_anvil_place.there || g_anvil.stage != Anvil::Stage::Idle) tell("stop", 0);
        g_anvil.forget();
        g_anvil_place = {};
        g_anvil.gripped[0] = g_anvil.gripped[1] = false;
        return;
    }
    if (now - asked > (g_anvil_place.there ? 120u : 300u)) {
        Mat4 view;
        Vec3 look, camera;
        if (stereo::engine_camera(view, look, camera) && tell("look", 0)) {
            asked = now;
            if (g_craft_asks.size() >= 16) g_craft_asks.pop_front();
            g_craft_asks.push_back({id, camera});
        }
    }
    Anvil::In in;
    Mat4 frame;
    in.dt = dt;
    const bool there = g_plugin_connected && g_hmd_valid && anvil_in_room(s, frame, in.side);
    in.can = there && playing;
    in.back = g_back_pressed && in.can;
    in.room = g_anvil_place.room, in.loads = g_anvil_place.loads;
    const Mat4 back = there ? inverse(frame) : Mat4{};
    // Without an answer for a while it isn't there; a moment's silence isn't leaving it.
    in.eye = there ? transform_point(back, position_of(g_hmd)) : Vec3{};
    in.look = there ? normalize(transform_direction(back, transform_direction(g_hmd, {0, 0, -1}))) : Vec3{0, 0, -1};
    for (int hand = 0; hand < 2; ++hand) {
        Anvil::Hand& h = in.hands[hand];
        h.grip = down[hand];
        // Over your shoulder is where your things hang.
        h.free = free[hand] && !is_shoulder(body_place(on_body(g_hmd, g_body_facing.yaw, position_of(g_view.hands[hand].pose)),
                                                       s.left_handed ? 0 : 1, s.hip_drop));
        h.valid = there && g_view.hands[hand].valid;
        if (!h.valid) continue;
        h.metal = g_anvil_place.metal && hand == item_hand(s);
        h.hammer = holds_hammer(hand);
        h.palm = transform_point(back, hand_point(s, hand));
        h.tip = transform_point(back, position_of(g_view.hands[hand].pose));
        h.head = transform_point(back, hammer_head(s, hand));
    }
    const int near_before = g_anvil.near_choice;
    const Anvil::Out out = g_anvil.step(in);
    for (int hand = 0; hand < 2; ++hand) {
        if (out.struck[hand]) haptic(s, hand, 0.09f, 90.0f, 1.0f);
        if (out.tapped[hand]) haptic(s, hand, 0.02f, 160.0f, 0.3f);
        if (out.touched[hand] || out.took[hand]) haptic(s, hand, 0.05f, 110.0f, 0.7f);
        if (out.refused[hand]) haptic(s, hand, 0.12f, 50.0f, 0.4f);
        if (out.took[hand]) logf("Bench: took the tool with the %s grip", hand == 0 ? "left" : "right");
        if (out.tapped[hand]) logf("Bench: the tool came down too slowly to count");
    }
    if (out.laid) haptic(s, item_hand(s), 0.05f, 110.0f, 0.7f);
    if (g_anvil.near_choice >= 0 && g_anvil.near_choice != near_before)
        for (const Anvil::Place& place : g_anvil.places())
            for (int hand = 0; hand < 2; ++hand)
                if (place.which == g_anvil.near_choice && in.hands[hand].valid &&
                    length(in.hands[hand].tip - place.at) < Anvil::kNear)
                    haptic(s, hand, 0.012f, 160.0f, 0.2f);
    if (out.step) {
        logf("Bench: asked to %s %d, %.1f blocks away", out.step, out.choice, length(in.eye));
        tell(out.step, out.choice);
    }
}

FistTrigger g_fist_trigger;
float g_string_let_go = 9;  // seconds since your hand had a bow's string or an arrow

// Whether that hand is your other one, empty and with nothing else to do, so
// it can punch. The plugin does the hitting: Hytale's own click would use what
// the main hand holds.
bool free_fist(const Settings& s, int hand) {
    if (!s.both_fists || !g_plugin_connected || hand == item_hand(s) || !g_view.hands[hand].valid) return false;
    if (g_shield_ready || (g_held_kind == "weapon" && item_in_both())) return false;
    if (g_offhand.shows && g_offhand.active >= 0 && !g_offhand.names[g_offhand.active].empty()) return false;
    if (g_held_kind == "bow" && g_string_let_go < 0.5f) return false;
    // Holding on to something, or about to.
    return !g_two_hands && !g_two_hand_near && !g_reload_near && !g_gliding && !g_mounted && !g_climb.grip[hand] &&
           !g_hands_on.holding[hand] && !g_body.holding[hand] && !g_catch[hand].caught && !g_anvil.gripped[hand];
}

// Throwing what's in your hand yourself (see ThrowArm). The plugin starts the
// projectile there; Hytale's button isn't pressed at all.
ThrowArm g_throw_arm;
bool throws_by_hand(const Settings& s) {
    return s.throw_by_hand && g_plugin_connected && g_held.throws && !g_throw_refused && !g_two_hands &&
           g_view.hands[item_hand(s)].valid;
}

void send_throw(const Settings& s, const Vec3& way, float power, bool pointed) {
    static int id = 0;
    HandRay ray;
    float look[3];
    const int hand = item_hand(s);
    if (!plugin_axes(s, hand_point(s, hand), way, ray, look) ||
        !plugin().send_line(format_throw_message(++id, ray, power, pointed, look)))
        return;
    logf("Threw a %s: %s, %.0f%% of Hytale's speed", g_held_kind.c_str(), pointed ? "where your hand points" : "by arm",
         power * 100);
    g_thrown_for = 0.35f;  // then the next one of the stack, if there is one
    haptic(s, hand, 0.03f + 0.03f * power, 110.0f, 0.4f + 0.6f * power);
}

// An empty hand's grip grabs what flies past. free: whether the grip has
// nothing else to hold.
void catch_thrown(const Settings& s, const bool down[2], const bool free[2], bool can, float dt) {
    for (int hand = 0; hand < 2; ++hand) {
        const bool empty = hand == item_hand(s) ? g_held_kind == "none" : !item_in_both() && !g_two_hands;
        if (!g_catch[hand].step(down[hand], can && s.catch_thrown && free[hand] && empty && g_view.hands[hand].valid, dt))
            continue;
        HandRay ray;
        float look[3];
        if (plugin_axes(s, hand_point(s, hand), {0, 0, -1}, ray, look))
            plugin().send_line(format_catch_message(hand, ray.origin, look));
    }
}

// Tells the plugin where your weapon or shield is while it moves, so it can
// meet a blow.
void send_guard(const Settings& s, bool can, float dt) {
    static GuardMotion motion[2];
    static uint64_t sent[2] = {};
    const int main = item_hand(s);
    for (int hand = 0; hand < 2; ++hand) {
        const bool shield = hand == main ? g_held_kind == "shield" : g_shield_ready;
        const bool armed = hand == main ? shield || g_held_kind == "weapon" || g_held_kind == "spear" || g_held_kind == "staff"
                                        : shield || (g_held_kind == "weapon" && item_in_both());
        Vec3 origin, way;
        const bool known = can && s.parry && g_plugin_connected && armed && !(g_two_hands && hand != main) &&
                           g_view.hands[hand].valid && swing_ray(hand, true, origin, way);
        const float reach = shield ? 0.35f : std::max(stereo::held_item_reach(), 0.3f);
        const Vec3 middle = known ? origin + way * (0.5f * reach / std::max(s.world_scale, 0.1f)) : Vec3{};
        if (!motion[hand].step(known, middle, dt) || GetTickCount64() - sent[hand] < 25) continue;
        // Around a shield's handle, not only up from it.
        if (shield) origin = origin - way * 0.15f;
        HandRay ray;
        float look[3];
        if (!plugin_axes(s, origin, way, ray, look)) continue;
        const Vec3 moves = transform_direction(rotation_y(g_yaw_offset), motion[hand].velocity) * s.world_scale;
        const float axes[3] = {moves.x, moves.y, moves.z};
        plugin().send_line(format_guard_message(hand, ray, reach, shield ? 0.35f : 0.05f, axes, look));
        sent[hand] = GetTickCount64();
        g_guard_hand = hand;
    }
}

// Whether a hand is over a shoulder, to take an arrow. Behind your head it can
// drop out of the cameras' sight, so where it was counts for a moment.
bool over_shoulder(const Settings& s, int hand, float dt) {
    static bool there[2] = {};
    static float unseen[2] = {};
    if (g_view.hands[hand].valid && g_hmd_valid) {
        const int place = body_place(on_body(g_hmd, g_body_facing.yaw, position_of(g_view.hands[hand].pose)),
                                     s.left_handed ? 0 : 1, s.hip_drop, there[hand] ? 0.04f : 0.0f);
        there[hand] = is_shoulder(place);
        unseen[hand] = 0;
    } else if ((unseen[hand] += dt) > 0.4f) {
        there[hand] = false;
    }
    return there[hand];
}

void handle_events() {
    ::vr::VREvent_t event{};
    while (::vr::VRSystem()->PollNextEvent(&event, sizeof(event))) {
        if (event.eventType == ::vr::VREvent_Quit) {
            logf("SteamVR is closing");
            ::vr::VRSystem()->AcknowledgeQuit_Exiting();
            g_stop_requested = true;
        }
        if (event.eventType == ::vr::VREvent_KeyboardCharInput || event.eventType == ::vr::VREvent_KeyboardDone ||
            event.eventType == ::vr::VREvent_KeyboardClosed || event.eventType == ::vr::VREvent_KeyboardClosed_Global)
            keyboard_event(event);
    }
}

// Where the HUD shows in the world: on the panel, or while Hytale's map is
// open on a sheet in the hand that doesn't point.
Screen world_screen(const Settings& s) {
    const int hand = s.left_handed ? 1 : 0;
    const HandView& holder = g_view.hands[hand];
    if (!s.held_map || !g_map.open || g_context.menu_open || !holder.valid) return g_hud_panel;
    return held_map(holder.pose, kPalm, hand == 0, s.held_map_width,
                    g_context.render_aspect > 0 ? g_context.render_aspect : 16.0f / 9.0f);
}

// What the buttons do, along the top of a held map.
void write_on_map(const Settings& s) {
    static AmmoPicture picture;
    static int shown = -1;
    static uint64_t serial = 0;
    g_view.sheet_hints = nullptr;
    if (!g_view.sheet || !s.map_hints || !s.controller_input) return;
    if (shown != static_cast<int>(s.swap_sticks)) {
        shown = s.swap_sticks;
        const std::string move = s.swap_sticks ? "Right" : "Left", zoom = s.swap_sticks ? "Left" : "Right";
        picture = draw_map_hints({move + " stick: move     " + zoom + " stick: zoom     A: find me     X: mark     B: close",
                                  "Trigger: drag     Other trigger: menu     Hold both and stretch: zoom"});
        ++serial;
    }
    g_view.sheet_hints = &picture;
    g_view.sheet_hints_serial = serial;
}

// The controllers on Hytale's map, turned into what its mouse does.
MapControls::Out map_controls(const Settings& s, float move_x, float move_y, float zoom, const Pressed& main,
                              const Pressed& other, bool center, bool marker, float dt) {
    MapControls::In in;
    in.main_trigger = main.down;
    in.other_trigger = other.down;
    in.center = center;
    in.marker = marker;
    in.hovering = g_was_hovering;
    in.move_x = stick_curve(move_x, s.deadzone);
    in.move_y = stick_curve(move_y, s.deadzone);
    in.zoom = stick_curve(zoom, s.deadzone);
    if (g_view.hands[0].valid && g_view.hands[1].valid)
        in.hands_apart = length(position_of(g_view.hands[0].pose) - position_of(g_view.hands[1].pose));
    Mat4 view;
    Vec3 forward, position;
    if (g_map_view_known && stereo::engine_camera(view, forward, position)) {
        in.offset_known = true;
        map_offset(g_map_view, position.x / 32.0f, position.z / 32.0f, in.right, in.down);
    }
    const int hand = s.left_handed ? 0 : 1;
    if (center) {
        logf("Map: centering on you, %.2f views right and %.2f down of the middle%s", -in.right, -in.down,
             in.offset_known ? "" : " (not known)");
        haptic(s, hand, 0.02f, 160.0f, 0.4f);
    }
    if (marker && in.hovering) haptic(s, hand, 0.03f, 140.0f, 0.6f);
    const MapControls::Out out = g_map_controls.step(in, dt);
    if (out.centered) logf("Map: centered on you");
    if (out.lost) logf("Map: couldn't center on you; still %.2f right and %.2f down", -in.right, -in.down);
    return out;
}

uint64_t g_item_mesh_serial = 1;
float fist_unit(const Settings& s);

// The oars drawn in your hands, from Hytale's boat model.
struct OarMeshes {
    std::shared_ptr<const items::Loaded> loaded;
    bool failed = false;
    std::vector<blocky::Vertex> mesh[2];
    uint64_t serial[2] = {}, texture = 0;
} g_oars;

bool have_oars(const Settings& s) {
    if (g_oars.loaded) return true;
    if (g_oars.failed) return false;
    const auto loaded = items::loose(R"({"id":"Boat","kind":"item","model":"Items/Vehicles/Boat/Boat.blockymodel",)"
                                     R"("texture":"Items/Vehicles/Boat/Boat_Texture.png"})", fist_unit(s));
    if (!loaded) return false;
    for (int oar = 0; oar < 2; ++oar) {
        if (!build_oar(loaded->item.model, oar, loaded->item.width, loaded->item.height, g_oars.mesh[oar])) {
            g_oars.failed = true;
            logf("Rowing: this Hytale's boat has other oars, so they aren't drawn in your hands");
            return false;
        }
        g_oars.serial[oar] = g_item_mesh_serial++;
    }
    g_oars.texture = loaded->serial;
    g_oars.loaded = loaded;
    return true;
}

// Boats: your view turns along with the one you're in, and you row it with
// its oars (see Rowing).
Rowing g_rowing;
Rowing::Out g_row;
BoatTurn g_boat_turn;
struct BoatPlace {
    bool found = false;
    Mat4 body;                 // as Hytale drew it last frame, from its camera
    uint64_t seen = 0;         // when it was last found
    float yaw = 0;             // the way its bow points, in Hytale's world
    float speed = 0;           // ahead, smoothed
    Vec3 camera;
    bool have_camera = false;
} g_boat;
uint64_t g_oars_told_at = 0;
GetOut g_get_out;
uint64_t g_boarded_at = 0;
bool in_boat() { return g_plugin_connected && g_mounted && (g_held.boat || g_held.passenger); }
float g_oar_buzz[2] = {};

// The boat's own space (see Rowing) in standing space.
Mat4 boat_in_room(const Settings& s) {
    const float meters = 1 / std::max(s.world_scale, 0.1f);
    return translation(g_neutral) * rotation_y(-g_yaw_offset) * scale({meters, meters, meters}) *
           translation(stereo::view_offset() * -1.0f) * g_boat.body * scale({32, 32, 32});
}

// Finds the boat you're in, and turns your view with it.
void follow_boat(const Settings& s, float dt) {
    const bool aboard = g_plugin_connected && (g_held.boat || g_held.passenger) && g_world_frame && g_hmd_valid;
    stereo::want_boat(aboard);
    const bool was = g_boat.found;
    Mat4 engine_view;
    Vec3 look, camera;
    g_boat.found = aboard && stereo::engine_camera(engine_view, look, camera) && stereo::own_boat(g_boat.body);
    if (!g_boat.found) {
        // Missing it for a frame doesn't lose it, so what it turned meanwhile still counts.
        if (!aboard || GetTickCount64() - g_boat.seen > 500) g_boat_turn.step(false, 0), g_boat.have_camera = false;
        if (!aboard) g_boat = {};
        return;
    }
    if (!was && !g_boat.seen) {
        const Vec3 at = position_of(g_boat.body);
        logf("Boat: found the one you're in, at %.2f %.2f %.2f from Hytale's camera", at.x, at.y, at.z);
    }
    g_boat.seen = GetTickCount64();
    Vec3 bow = transform_direction(g_boat.body, {0, 0, 1});
    bow.y = 0;
    bow = normalize(bow);
    g_boat.yaw = yaw_of(bow);
    const float turned = g_boat_turn.step(true, g_boat.yaw);
    if (s.turn_with_boat && g_world_aligned) {
        g_yaw_offset = MouseFollower::wrap(g_yaw_offset + turned);
        g_motion = std::fmax(g_motion, std::fmin(1.0f, std::fabs(turned) / std::fmax(dt, 1e-3f) / BoatLaw::kTurn));
    }
    if (g_boat.have_camera) {
        const float went = std::clamp(dot(camera - g_boat.camera, bow) / std::fmax(dt, 1e-3f), -15.0f, 15.0f);
        g_boat.speed += (went - g_boat.speed) * std::fmin(1.0f, 5.0f * dt);
    } else {
        g_boat.speed = 0;
    }
    g_boat.camera = camera, g_boat.have_camera = true;
}

// Taking the oars and rowing with them. down: the grip buttons. free: whether
// that grip may take one. x, y: the stick, which steers the boat otherwise.
void row_boat(const Settings& s, const bool down[2], const bool free[2], bool can, float x, float y, bool sprint, float dt) {
    const bool rows = s.row_boats && g_plugin_connected && g_held.boat;
    Rowing::In in;
    in.available = rows && can && g_boat.seen && GetTickCount64() - g_boat.seen < 500;
    in.measuring = g_boat.found && g_boat.have_camera;
    in.measured = g_boat.speed;
    in.sprint = sprint, in.pull = s.pull_to_row, in.power = s.row_power;
    const Mat4 to_boat = in.available ? inverse(boat_in_room(s)) : Mat4{};
    for (int hand = 0; hand < 2; ++hand) {
        in.valid[hand] = in.available && g_view.hands[hand].valid;
        in.down[hand] = down[hand], in.free[hand] = free[hand];
        if (in.valid[hand])
            in.palm[hand] = transform_point(to_boat, position_of(g_view.hands[hand].pose * translation(kPalm)));
    }
    const int reached[2] = {g_rowing.reach(0), g_rowing.reach(1)};
    g_row = g_rowing.step(in, rows ? stick_to_keys(x, y, s.deadzone) : MoveKeys{}, sprint, dt);
    if (g_row.rowing) g_motion = std::fmax(g_motion, std::fmin(1.0f, std::fabs(g_boat.speed) / BoatLaw::kAhead));
    for (int hand = 0; hand < 2; ++hand) {
        const int oar = g_rowing.oar_of(hand);
        if (g_row.took[hand]) {
            haptic(s, hand, 0.05f, 110.0f, 0.7f);
            logf("Rowing: took the %s oar with the %s hand", oar == 0 ? "left" : "right", hand == 0 ? "left" : "right");
        } else if (g_row.missed[hand] > 0 && g_row.missed[hand] < 1) {
            logf("Rowing: the %s hand closed %.2f blocks from the nearest oar", hand == 0 ? "left" : "right", g_row.missed[hand]);
        } else if (g_rowing.reach(hand) >= 0 && reached[hand] < 0) {
            haptic(s, hand, 0.012f, 160.0f, 0.2f);
        }
        // The water pulls on the blade.
        if (oar < 0 || (g_oar_buzz[hand] -= dt) > 0) continue;
        g_oar_buzz[hand] = 0.05f;
        if (g_row.splash[oar] > 0) haptic(s, hand, 0.04f, 90.0f, 0.3f + 0.4f * g_row.splash[oar]), g_oar_buzz[hand] = 0.08f;
        else if (g_row.drag[oar] > 0.05f) haptic(s, hand, 0.03f, 55.0f, 0.08f + 0.4f * g_row.drag[oar]);
    }
    if (!g_plugin_connected) return;
    for (int oar = 0; oar < 2; ++oar)
        if (g_row.splash[oar] > 0)
            plugin().send_line(format_splash_message(oar, g_rowing.oars[oar].sweep, g_row.splash[oar]));
    // Hytale's oars go once there are others to see in their place.
    const uint64_t now = GetTickCount64();
    const int own = rows && have_oars(s) && g_boat.seen && now - g_boat.seen < 2000;
    if (g_oars_told < 0 && !own) return;  // it draws them anyway
    if ((own != g_oars_told || (own && now - g_oars_told_at > 1000)) && plugin().send_line(format_row_message(own)))
        g_oars_told = own ? 1 : -1, g_oars_told_at = now;
    if (!own) g_oars_hidden = false;
}

void controls(const FrameContext& context, float dt) {
    static Settings packing;
    if (g_pack_open) packing = while_packing(*context.settings);
    const Settings& s = g_pack_open ? packing : *context.settings;
    poll_plugin(s);
    // Even once the keyboard is closed: the last Enter may still be on its way.
    g_type_queue.step(sdl::inject_text, sdl::inject_key);
    if (g_chat_check_at && GetTickCount64() >= g_chat_check_at) {
        g_chat_check_at = 0;
        logf("A second after the chat key (scancode %d), Hytale %s", s.key_chat,
             context.game_relative ? "still has mouse look on: chat may not have opened" : "shows a cursor");
    }
    for (HandView& hand : g_view.hands) hand.laser = hand.hovering = false;
    g_view.character_arms = s.character_arms;
    g_view.arm_scale = s.arm_size / (32.0f * std::max(s.world_scale, 0.1f));
    g_view.dot = false;
    g_motion = 0;
    follow_boat(s, dt);
    if (!in_boat()) g_boarded_at = 0;
    else if (!g_boarded_at) g_boarded_at = GetTickCount64();
    if (!g_actions.ready) return;
    if (g_hurt > 0) {
        if (s.damage_buzz && s.controller_input)
            for (int hand = 0; hand < 2; ++hand) haptic(s, hand, 0.06f + 0.16f * g_hurt, 70.0f, g_hurt);
        g_hurt = 0;
    }

    ::vr::VRActiveActionSet_t active{};
    active.ulActionSet = g_actions.set;
    ::vr::VRInput()->UpdateActionState(&active, sizeof(active), 1);

    for (int hand = 0; hand < 2; ++hand) g_view.hands[hand].valid = hand_pose(hand, g_view.hands[hand].pose);

    // With the sticks swapped, each does the other's work, its click too, so
    // the right grip's pick and rotate go with the stick that turns you.
    const ::vr::VRActionHandle_t move_stick = s.swap_sticks ? g_actions.look : g_actions.move;
    const ::vr::VRActionHandle_t turn_stick = s.swap_sticks ? g_actions.move : g_actions.look;
    const ::vr::VRActionHandle_t move_click = s.swap_sticks ? g_actions.recenter : g_actions.sprint;
    const ::vr::VRActionHandle_t turn_click = s.swap_sticks ? g_actions.sprint : g_actions.recenter;

    // In the world the right grip held makes the face buttons and the turning
    // stick's click Hytale's abilities and pick block (see GripChord).
    const bool chord_world = s.controller_input && g_world_frame && context.game_relative && !context.menu_open;
    // Not with something underway that a button holds.
    use_backpack(s, chord_world && (!g_typing.up || g_searching) && !g_radial.open && !g_offhand_radial.open && !g_gliding &&
                        !g_climb.moving() && !g_two_hands && !g_string_grip && g_anvil.stage == Anvil::Stage::Idle &&
                        g_hands_on.hand < 0 && !boolean(g_actions.primary).down && !boolean(g_actions.secondary).down &&
                        !g_bow.drawn, dt);
    // Your other hand's grip takes hold of a two-handed item when it's on it;
    // then it doesn't crouch (left) or interact and change buttons (right).
    const int free_hand = 1 - item_hand(s);
    const bool grabbing = g_grab.step(boolean(free_hand == 0 ? g_actions.crouch : g_actions.hotbar_next).down,
                                      chord_world && g_two_hand_near);
    // A fist closed around a crossbow's string squeezes the grip as well; that
    // doesn't crouch or interact either.
    const Pressed string_grip = boolean(free_hand == 0 ? g_actions.crouch : g_actions.hotbar_next);
    if (!string_grip.down) g_string_grip = false;
    else if (chord_world && string_grip.pressed && g_reload_near) g_string_grip = true;
    // Either grip takes hold of a block that hand is at, and then does nothing
    // else either. The item goes first.
    {
        const bool down[2] = {boolean(g_actions.crouch).down, boolean(g_actions.hotbar_next).down};
        const bool free[2] = {!(grabbing && free_hand == 0), !(grabbing && free_hand == 1)};
        const bool playing = chord_world && !g_typing.up && !g_radial.open && !g_offhand_radial.open && !g_pack_open;
        // Your body comes before a wall behind you, but not while you climb.
        bool at_rest[2] = {free[0] && !g_climb.grip[0], free[1] && !g_climb.grip[1]};
        // An oar is right in front of you, before what else that hand could reach.
        {
            bool may_row[2];
            for (int hand = 0; hand < 2; ++hand)
                may_row[hand] = at_rest[hand] && !g_body.holding[hand] && !g_catch[hand].caught &&
                                !g_hands_on.holding[hand] && !g_anvil.gripped[hand] && !g_string_grip;
            float x, y;
            stick(move_stick, x, y);
            row_boat(s, down, may_row, playing, x, y, boolean(move_click).down || g_sprinting, dt);
            for (int hand = 0; hand < 2; ++hand)
                at_rest[hand] = at_rest[hand] && !g_rowing.grip[hand] && g_rowing.reach(hand) < 0;
        }
        const bool using_item = boolean(g_actions.primary).down || boolean(g_actions.secondary).down || g_two_hands ||
                                g_bow.nocked || g_bow.drawn || g_string_grip;
        const bool for_hammer[2] = {at_rest[0] && !g_body.holding[0] && !g_hands_on.holding[0],
                                    at_rest[1] && !g_body.holding[1] && !g_hands_on.holding[1]};
        take_back_button(s, playing && !g_gliding && !g_climb.moving());
        craft_by_hand(s, down, for_hammer, playing && !g_gliding && !g_climb.moving(), dt);
        for (int hand = 0; hand < 2; ++hand) at_rest[hand] = at_rest[hand] && !g_anvil.gripped[hand];
        const bool usable[2] = {at_rest[0] && !g_body.holding[0], at_rest[1] && !g_body.holding[1]};
        grab_blocks(s, down, usable, playing && !using_item && !g_gliding && !g_climb.moving() && !in_boat());
        for (int hand = 0; hand < 2; ++hand)
            at_rest[hand] = at_rest[hand] && !g_hands_on.holding[hand] && !g_hands_on.touching(hand);
        grab_off_body(s, down, at_rest, playing && !using_item && !g_gliding && !g_climb.moving(), dt);
        const bool may_catch[2] = {at_rest[0] && !g_body.holding[0], at_rest[1] && !g_body.holding[1]};
        catch_thrown(s, down, may_catch, playing && !g_gliding, dt);
        const bool may_hold[2] = {
            free[0] && !g_rowing.grip[0] && !g_body.holding[0] && !g_catch[0].caught && !g_hands_on.holding[0] && !g_anvil.gripped[0],
            free[1] && !g_rowing.grip[1] && !g_body.holding[1] && !g_catch[1].caught && !g_hands_on.holding[1] && !g_anvil.gripped[1]};
        move_by_hands(s, down, may_hold, playing, dt);
    }
    const bool crouch_grip = boolean(g_actions.crouch).down && !((grabbing || g_string_grip) && free_hand == 0) &&
                             !g_climb.grip[0] && !g_body.holding[0] && !g_catch[0].caught &&
                             !g_hands_on.holding[0] && !g_anvil.gripped[0] && !g_rowing.grip[0];
    const bool right_grip = boolean(g_actions.hotbar_next).down && !((grabbing || g_string_grip) && free_hand == 1) &&
                            !g_climb.grip[1] && !g_body.holding[1] && !g_catch[1].caught &&
                            !g_hands_on.holding[1] && !g_anvil.gripped[1] && !g_rowing.grip[1];
    const bool chord_grip = chord_world && right_grip;
    {
        static TalkButton button;
        static bool talking = false;
        const bool can_talk = s.talk_button && s.key_talk > 0 && chord_world && !g_typing.up;
        const TalkButton::Out click = button.step(boolean(turn_click).down, chord_grip, can_talk, dt);
        if (click.recenter) g_recenter = true;
        if (s.key_talk > 0) input::key(s.key_talk, click.talk);
        if (click.talk != talking) {
            haptic(s, s.swap_sticks ? 0 : 1, 0.03f, click.talk ? 160.0f : 90.0f, 0.4f);
            logf(click.talk ? "Talking (scancode %d)" : "Done talking (scancode %d)", s.key_talk);
        }
        talking = click.talk;
    }

    // While SteamVR's keyboard is up, the controllers type and do nothing else.
    {
        bool buttons = false;
        for (const auto action : {g_actions.primary, g_actions.secondary, g_actions.jump, g_actions.back,
                                  g_actions.inventory, g_actions.vr_menu, move_click, g_actions.hotbar_next})
            buttons = buttons || boolean(action).down;
        float x, y;
        stick(move_stick, x, y);
        const TypingMode::Out typing =
            g_typing.step(context.menu_open || boolean(g_actions.back).pressed || boolean(move_click).pressed ||
                              (g_searching && read_button(g_actions.back).pressed),
                          buttons, std::sqrt(x * x + y * y), dt);
        if (typing.close) {
            if (::vr::VROverlay()) ::vr::VROverlay()->HideKeyboard();
            logf("Keyboard closed (from the controllers or the VR menu)");
        }
        if (typing.muted) {
            if (boolean(g_actions.vr_menu).pressed) g_menu_button = true;  // the VR menu closes the keyboard
            drop_controller_state();
            return;
        }
    }

    // Holding the VR menu button in the world opens the radial menu; a tap
    // opens the VR menu. The slice is chosen with the right stick, since the
    // left thumb is on the button.
    {
        float x, y;
        stick(g_actions.look, x, y);
        // Nor while an arrow you let go is still waiting for Hytale to draw as far as you did.
        const bool busy = boolean(g_actions.primary).down || boolean(g_actions.secondary).down || g_bow.drawn;
        if (g_offhand_radial.open) {
            const int slots = static_cast<int>(g_offhand.names.size());
            const StickRadial::Out out = g_offhand_radial.step(
                !chord_world || !slots || boolean(g_actions.vr_menu).pressed || boolean(g_actions.back).pressed, x, y,
                slots + 1);
            if (out.moved) haptic(s, 1, 0.015f, 160.0f, 0.35f);
            if (out.pick >= 0) {
                haptic(s, 1, 0.03f, 140.0f, 0.6f);
                // The slice after the slots puts the item away.
                const int slot = out.pick < slots ? out.pick : -1;
                if (slot != g_offhand.active && (slot < 0 || !g_offhand.names[slot].empty())) take_offhand(slot);
            }
            // The press that closed it opens nothing else.
            g_radial = RadialMenu{};
            g_radial.was_down = boolean(g_actions.vr_menu).down;
            g_offhand_closing = !g_offhand_radial.open;
            return;
        }
        // Nor does that button or the stick act in Hytale until it's let go.
        g_offhand_closing = g_offhand_closing && chord_world &&
                            (boolean(g_actions.back).down || std::sqrt(x * x + y * y) >= RadialMenu::kMiddle);
        if (g_offhand_closing) {
            g_radial.was_down = boolean(g_actions.vr_menu).down;
            return;
        }
        const std::vector<RadialAction> slices = radial_slices(s.radial_shown);
        const RadialMenu::Out radial = g_radial.step(s.radial_menu && chord_world && !chord_grip, busy, boolean(g_actions.vr_menu).down,
                                                     x, y, dt, static_cast<int>(slices.size()));
        if (radial.tap && !chord_grip) g_menu_button = true;
        if (radial.opened) {
            make_way_for_radial(s);
        }
        if (radial.opened || radial.moved) haptic(s, 1, 0.015f, 160.0f, 0.35f);
        if (radial.pick >= 0 && radial.pick < static_cast<int>(slices.size())) {
            haptic(s, 1, 0.03f, 140.0f, 0.6f);
            radial_pick(s, slices[static_cast<size_t>(radial.pick)]);
        }
        // Chat from the VR menu's button, now that the menu is out of the way.
        if (g_open_chat && GetTickCount64() > g_open_chat) g_open_chat = 0;
        if (chord_world && g_open_chat.exchange(0)) {
            start_chat(s);
            drop_controller_state();
            return;
        }
        if (g_radial_key.key) {
            if (g_radial_key.until_pick) {
                const bool trigger = boolean(g_actions.primary).down || boolean(g_actions.secondary).down;
                if ((g_radial_key.pulled && !trigger) || boolean(g_actions.back).pressed) g_radial_key.seconds = 0, g_radial_key.frames = 0;
                g_radial_key.pulled = g_radial_key.pulled || trigger;
            }
            const bool down = !context.menu_open && (g_radial_key.frames > 0 || g_radial_key.seconds > 0);
            input::key(g_radial_key.key, down);
            --g_radial_key.frames;
            g_radial_key.seconds -= dt;
            if (!down) g_radial_key = RadialKey{};
        }
        if (radial.muted) return;
    }

    if (g_world_frame) g_view.screen = world_screen(s);  // a held map moves with your hand

    // Laser pointer: drives the mouse whenever Hytale shows a cursor or our menu is open.
    const bool pointer_mode = context.menu_open || !context.game_relative;
    const int pointer_hand = s.left_handed ? 0 : 1;
    HandView& pointer = g_view.hands[pointer_hand];
    bool hovering = false;
    const bool on_map = g_map.open && g_world_frame && pointer_mode && !context.menu_open && s.controller_input;
    MapControls::Out map;
    if (on_map) {
        float mx, my, zx, zy;
        stick(move_stick, mx, my);
        stick(turn_stick, zx, zy);
        const Pressed primary = boolean(g_actions.primary), secondary = boolean(g_actions.secondary);
        map = map_controls(s, mx, my, zy, s.left_handed ? secondary : primary, s.left_handed ? primary : secondary,
                           boolean(g_actions.jump).pressed, boolean(g_actions.inventory).pressed, dt);
    } else {
        g_map_controls = {};
    }
    const auto aim_mouse = [&](float u, float v, bool always) {
        const float x = u * static_cast<float>(context.window_points_w);
        const float y = v * static_cast<float>(context.window_points_h);
        // With the Windows cursor where it can click, straight into Hytale where it can't.
        const bool reaches = input::cursor_reaches(u, v);
        if (!always && reaches != sdl::pointing() && std::fabs(x - g_last_warp_x) <= 0.5f &&
            std::fabs(y - g_last_warp_y) <= 0.5f)
            return;
        if (reaches) sdl::warp_mouse(x, y);
        else sdl::point_mouse(x, y);
        static int last_reaches = -1;
        if (last_reaches != static_cast<int>(reaches)) {
            last_reaches = reaches;
            logf("The laser moves %s", reaches ? "the Windows cursor"
                                               : "Hytale's mouse directly (its window is covered, off the "
                                                 "monitor or not in focus there)");
        }
        g_last_warp_x = x;
        g_last_warp_y = y;
    };
    if (pointer.valid && pointer_mode) {
        const Vec3 origin = position_of(pointer.pose);
        const Vec3 direction = normalize(transform_direction(pointer.pose, {0, 0, -1}));
        const ScreenHit hit = hit_screen(g_view.screen, origin, direction);
        pointer.laser = true;
        pointer.laser_length = hit.hit ? hit.distance : 3.0f;
        if (hit.hit) {
            hovering = pointer.hovering = true;
            g_view.dot = true;
            const bool click = boolean(g_actions.primary).pressed || boolean(g_actions.secondary).pressed;
            if (click) g_click_hold = 0.12f;
            g_click_hold = std::fmax(0.0f, g_click_hold - dt);
            if (g_steady_u < 0 || !g_was_hovering) {
                g_steady_u = hit.u;
                g_steady_v = hit.v;
            } else if (g_click_hold <= 0) {
                // Faster moves follow more closely (a simple speed-adaptive filter).
                const float du = hit.u - g_steady_u, dv = hit.v - g_steady_v;
                const float speed = std::sqrt(du * du + dv * dv) / std::fmax(dt, 1e-3f);  // screen widths per second
                const float tau = 0.06f / (1.0f + 12.0f * speed);
                const float a = 1.0f - std::exp(-dt / tau);
                g_steady_u += du * a;
                g_steady_v += dv * a;
            }
            g_view.dot_u = g_steady_u;
            g_view.dot_v = g_steady_v;
            if (s.controller_input && !map.cursor) aim_mouse(g_steady_u, g_steady_v, !g_was_hovering);
        }
    }
    if (map.cursor) aim_mouse(map.u, map.v, false);
    if (!pointer_mode || !s.controller_input) sdl::stop_pointing();
    else if (!hovering && !map.cursor) sdl::laser_off();
    if (hovering && !g_was_hovering) haptic(s, pointer_hand, 0.015f, 150.0f, 0.25f);
    g_was_hovering = hovering;
    g_pointer_was_active = pointer_mode;

    if (s.controller_input && s.vr_keyboard && pointer_mode && !context.menu_open &&
        boolean(move_click).pressed) {
        open_keyboard(s, false);
        drop_controller_state();
        return;
    }

    if (!s.controller_input) {
        input::release_all();
        return;
    }

    // Triggers are the mouse buttons: the laser hand's trigger is the left click.
    // A hand on an oar does nothing with what was in it.
    const Pressed right_trigger = g_rowing.oar_of(1) >= 0 ? Pressed{} : boolean(g_actions.primary);
    const Pressed left_trigger = g_rowing.oar_of(0) >= 0 ? Pressed{} : boolean(g_actions.secondary);
    const int attack_hand = s.left_handed ? 0 : 1;
    for (float& c : g_swing.cooldown) c = std::fmax(0.0f, c - dt);
    // A click waits for the camera to turn to your hand's target before it counts down.
    if (g_swing.click_frames > 0 && (!g_act.aiming || g_act.pressing)) --g_swing.click_frames;
    if (g_plugin_click) {
        g_plugin_click = false;
        g_swing.click_frames = 3;
    }
    if (g_swing_sent_at && GetTickCount64() - g_swing_sent_at > 300) {
        g_swing_sent_at = 0;
        g_swing.click_frames = 3;
        static bool logged = false;
        if (!logged) {
            logged = true;
            logf("Plugin: no answer to a swing; the server plugin may be older than this build, so swings click");
        }
    }
    g_string_let_go = g_bow.nocked || g_bow.drawn || g_bow.carrying ? 0 : g_string_let_go + dt;
    const bool fists[2] = {free_fist(s, 0), free_fist(s, 1)};
    if (s.swing_to_hit && g_world_frame && context.game_relative && !context.menu_open &&
        (swings_to_hit() || fists[0] || fists[1])) {
        if (!swings_to_hit()) {
            g_swing.click_frames = 0;
            g_swing.pending[0] = g_swing.pending[1] = false;
        }
        const bool weapon =
            (g_held_kind == "weapon" || g_held_kind == "spear" || g_held_kind == "staff") && g_plugin_connected;
        // While the trigger charges a held move, a flick lets it go (below) instead.
        const bool charging = (s.swing_releases_charge || throws_by_hand(s)) && charges(g_held_kind) &&
                              (s.left_handed ? left_trigger.down : right_trigger.down);
        for (int hand = 0; hand < 2; ++hand) {
            const bool fist = fists[hand];
            if (!fist && (!swings_to_hit() || (hand != attack_hand && !item_in_both()))) continue;
            float speed = g_hand_speed[hand];
            // Its trigger does something else, or punches by itself.
            if (fist && (hand == 0 ? left_trigger : right_trigger).down) speed = 0;
            // Beside something you hold, only a punch counts, and not your
            // whole body going along with the other hand's swing.
            if (fist && g_held_kind != "none" &&
                (g_swing.cooldown[1 - hand] > 0 ||
                 !throws_punch(g_hand_velocity[hand], normalize(transform_direction(g_hmd, {0, 0, -1})))))
                speed = 0;
            // Reaching for the next hold, or a swim stroke, isn't a swing.
            if (g_climb.moving() ||
                (g_climb.swim && s.swim_strokes &&
                 !swings_in_water(g_hand_velocity[hand], normalize(transform_direction(g_hmd, {0, 0, -1})))))
                speed = 0;
            // Nor is pulling something off your body, until that hand slows down.
            if (g_drawn_for[hand] < 0.5f) {
                g_swing.armed[hand] = g_swing.pending[hand] = false;
                speed = std::fmax(speed, s.swing_speed * 0.5f);
            }
            // A tool at a bench works on what lies there; it doesn't hit the bench. A stroke of an oar hits nothing.
            if (g_anvil.claims(hand) || g_rowing.grip[hand]) {
                g_swing.armed[hand] = g_swing.pending[hand] = false;
                speed = std::fmax(speed, s.swing_speed * 0.5f);
            }
            if (charging && hand == attack_hand) {
                g_swing.armed[hand] = false;
                g_swing.pending[hand] = false;
            }
            if (g_swing.armed[hand] && speed > s.swing_speed && g_swing.cooldown[hand] <= 0) {
                g_swing.armed[hand] = false;
                g_swing.cooldown[hand] = 0.3f;
                if (fist) {
                    send_swing(hand, speed, s.world_scale, nullptr, 0, true);
                } else if (clicks_on_swing()) {
                    g_swing.click_frames = 3;  // Hytale's own click, toward where the hand points
                } else if (weapon && swing_start(hand, s.world_scale, g_swing.from[hand])) {
                    g_swing.pending[hand] = true;
                    g_swing.pending_t[hand] = 0;
                    g_swing.peak[hand] = speed;
                } else if (!send_swing(hand, speed, s.world_scale)) {
                    g_swing.click_frames = 3;  // long enough for Hytale to see the press
                }
                haptic(s, hand, 0.04f, 120.0f, 0.6f);
            }
            if (g_swing.pending[hand]) {
                g_swing.pending_t[hand] += dt;
                g_swing.peak[hand] = std::fmax(g_swing.peak[hand], speed);
                // Sent as the swing slows, or after a quarter second at most.
                if (speed < s.swing_speed * 0.5f || g_swing.pending_t[hand] > 0.25f) {
                    g_swing.pending[hand] = false;
                    if (send_swing(hand, g_swing.peak[hand], s.world_scale, &g_swing.from[hand],
                                   stereo::held_item_reach()))
                        g_swing_sent_at = GetTickCount64();
                    else
                        g_swing.click_frames = 3;
                }
            }
            if (speed < s.swing_speed * 0.5f) g_swing.armed[hand] = true;
        }
    } else {
        g_swing.click_frames = 0;
        g_swing.pending[0] = g_swing.pending[1] = false;
    }
    bool primary = (s.left_handed ? left_trigger.down : right_trigger.down) || g_swing.click_frames > 0;
    // At a crossbow's string your other hand's trigger takes the string, and
    // until you let go of it, it isn't Hytale's use button.
    const Pressed& other_trigger = s.left_handed ? right_trigger : left_trigger;
    const bool can_pull = s.crossbow_string_reload && g_held_kind == "crossbow" && g_other_known && g_world_frame &&
                          !pointer_mode && !context.menu_open && context.game_relative;
    const StringPull::Out string_pull =
        g_string_pull.step(can_pull, other_trigger.down, other_trigger.pressed, g_reload_near, g_other_at.z);
    if (string_pull.took) haptic(s, 1 - item_hand(s), 0.03f, 180.0f, 0.5f);
    if (string_pull.locked) haptic(s, 1 - item_hand(s), 0.07f, 180.0f, 0.9f);
    bool use = other_trigger.down && !g_string_pull.holding;
    // With both hands empty, the other trigger punches with its own hand.
    // Hytale has no use for it then.
    const int other_hand = 1 - attack_hand;
    const bool punches = g_held_kind == "none" && fists[other_hand] && g_world_frame && !pointer_mode &&
                         !context.menu_open && context.game_relative && !g_climb.moving() && !g_anvil.claims(other_hand);
    if (g_fist_trigger.step(punches, use, dt) && send_swing(other_hand, 0, s.world_scale, nullptr, 0, true))
        show_strike(s, other_hand, false);
    if (punches) use = false;
    // A pull of the trigger strikes with a weapon at once, and holding it on
    // charges the weapon's held move (see TriggerStrike).
    const Pressed& attack_trigger = s.left_handed ? left_trigger : right_trigger;
    const bool quick = s.trigger_strikes && g_held_kind == "weapon" && g_world_frame && !pointer_mode &&
                       !context.menu_open && context.game_relative;
    TriggerStrike::Out strike;
    if (quick) strike = g_trigger_strike.step(attack_trigger.down, attack_trigger.pressed, g_attack_down, dt);
    else g_trigger_strike = TriggerStrike{};
    // What your arm throws: the plugin lets it go from your hand, and Hytale's
    // button stays up. A tap throws where you point, or stabs with a spear.
    const bool arm_throws = g_world_frame && !pointer_mode && !context.menu_open && context.game_relative &&
                            throws_by_hand(s) && !g_food.at_mouth;
    bool stab = false;
    if (arm_throws) {
        const ThrowArm::Out let = g_throw_arm.step(attack_trigger.down, g_hand_velocity[attack_hand],
                                                   normalize(transform_direction(g_hmd, {0, 0, -1})),
                                                   s.swing_releases_charge, s.throw_strength, dt);
        stab = let.tapped && g_held_kind == "spear";
        // A tick as it's ready to be thrown.
        static bool winding = false;
        if (g_throw_arm.winding() && !winding) haptic(s, attack_hand, 0.03f, 160.0f, 0.5f);
        winding = g_throw_arm.winding();
        if (let.threw) {
            send_throw(s, let.way, let.power, false);
        } else if (let.tapped && !stab) {
            Vec3 from, points;
            if (action_ray(s, false, from, points)) send_throw(s, points, 1, true);
        }
        primary = g_swing.click_frames > 0;
        g_throw = Throw{};
    } else {
        g_throw_arm.reset();
    }
    // Charged moves: hold the trigger, then swing or throw to let go. A
    // thrown item keeps the button down a few frames more while the camera
    // turns the way your hand threw.
    if (arm_throws) {
        g_charge_primary = g_charge_use = ChargeRelease{};
    } else if (s.swing_releases_charge && charges(g_held_kind) && g_world_frame && !pointer_mode && !context.menu_open &&
        context.game_relative) {
        const bool flick = g_hand_speed[attack_hand] > s.swing_speed;
        const int settle = thrown(g_held_kind) ? 8 : 0;
        bool fired_primary = false, fired_use = false;
        const bool primary_held = g_charge_primary.step(quick ? strike.charging : attack_trigger.down, flick, dt, settle,
                                                        fired_primary);
        // Only thrown items let the use button go on a flick (a kunai).
        const bool use_held = g_held_kind == "throw"
                                  ? g_charge_use.step(use, flick, dt, settle, fired_use)
                                  : use;
        primary = primary_held || strike.button || g_swing.click_frames > 0;
        use = use_held;
        if ((fired_primary || fired_use) && settle > 0 && length(g_hand_velocity[attack_hand]) > 0.5f)
            g_throw = Throw{settle, normalize(g_hand_velocity[attack_hand])};
        if (fired_primary || fired_use) {
            haptic(s, attack_hand, 0.05f, 110.0f, 0.8f);
        }
    } else {
        if (quick) primary = strike.button || g_swing.click_frames > 0;
        g_charge_primary = ChargeRelease{};
        g_charge_use = ChargeRelease{};
        g_throw = Throw{};
    }
    const bool in_world = g_world_frame && !pointer_mode && !context.menu_open && context.game_relative;
    const int holder = item_hand(s);
    if (in_world && g_held_kind == "bow" && g_rowing.oar_of(0) < 0 && g_rowing.oar_of(1) < 0) {
        // The bow is in your other hand; the attack hand's trigger is the string.
        const int string_hand = 1 - holder;
        const Pressed& grab = s.left_handed ? left_trigger : right_trigger;
        const HandView& bow = g_view.hands[holder];
        const HandView& string = g_view.hands[string_hand];
        const auto buzz = [&](int hand, float seconds, float frequency, float amplitude) {
            haptic(s, hand, seconds, frequency, amplitude);
        };
        const bool tracked = bow.valid && string.valid;
        const Vec3 grip = hand_point(s, holder), fingers = hand_point(s, string_hand);
        const float pull = length(fingers - grip);
        // The string, or where it would be: just behind the bow hand, toward you.
        const Vec3 to_you = position_of(g_hmd) - grip;
        const Vec3 at = g_string_known ? transform_point(bow.pose, g_string_at)
                                       : grip + (length(to_you) > 0.01f ? normalize(to_you) * 0.06f : Vec3{});
        Vec3 leaves;
        if (g_bow.nocked && tracked && grab.down) arrow_ray(s, holder, leaves, g_bow_way);
        // Hytale has had a moment to take the new steps in.
        if (!g_bow.nocked && !g_bow.drawn)
            g_bow.quick = g_quick_bow_since && GetTickCount64() - g_quick_bow_since > 500;
        // An arrow from over your shoulder: it stays in your fingers until it's on the string.
        const bool back = over_shoulder(s, string_hand, dt);
        if (s.back_arrows && back && grab.pressed && !g_bow.nocked && !g_bow.drawn) {
            const bool have = g_held.spare != 0 || g_held.endless;
            g_bow.carrying = have;
            buzz(string_hand, have ? 0.05f : 0.12f, have ? 140.0f : 50.0f, have ? 0.8f : 0.4f);
            if (!have) logf("No arrows left to take from your back");
        }
        const bool was_drawn = g_bow.drawn;
        const BowDraw::Out shot = g_bow.step_draw(tracked, grab.down, grab.pressed, 
                                                  length(fingers - at) < kStringReach * (g_bow.carrying ? 1.5f : 1.0f),
                                                  pull, !g_act.aiming || g_act.pressing, !g_act.aiming || g_act.ready, dt);
        if (shot.took) {
            g_bow_way = normalize(transform_direction(bow.pose, {0, 0, -1}));
            buzz(string_hand, 0.02f, 180.0f, 0.5f);
            buzz(holder, 0.02f, 180.0f, 0.3f);
        }
        // The string creaks harder the further it's pulled.
        if (g_bow.nocked && g_bow.drawn && (g_bow.buzz -= dt) <= 0) {
            const float tension = std::clamp(pull / kFullPower, 0.0f, 1.0f);
            buzz(string_hand, 0.01f, 90.0f + 80.0f * tension, 0.08f + 0.35f * tension);
            g_bow.buzz = 0.06f;
        }
        // A click in both hands as each strength is reached, the last the strongest.
        if (shot.stronger) {
            const float strength = static_cast<float>(g_bow.ready) / kBowStepCount;
            const bool full = g_bow.ready == kBowStepCount;
            buzz(string_hand, full ? 0.07f : 0.025f, 200.0f, full ? 1.0f : 0.25f + 0.4f * strength);
            buzz(holder, full ? 0.05f : 0.02f, 160.0f, full ? 0.8f : 0.15f + 0.3f * strength);
            if (full) g_bow.buzz = 0.2f;  // nothing right after, so it stands out
        }
        if (was_drawn && !g_bow.drawn) {
            buzz(string_hand, 0.03f, 220.0f, 0.7f);
            buzz(holder, 0.05f, 140.0f, 0.8f);
        }
        primary = g_bow.drawn;
    } else {
        g_bow = BowDraw{};
    }
    if (in_world && g_held_kind != "bow") {
        if (arm_throws ? stab : attack_trigger.pressed && !quick) g_taps.primary = 4;
        if (!punches && other_trigger.pressed && !g_string_pull.holding) g_taps.use = 4;
        primary = primary || g_taps.primary > 0;
        use = use || g_taps.use > 0;
    } else {
        g_taps = Taps{};
    }
    // Food held up to your mouth is eaten: Hytale's use, held while it's
    // there, with your character standing so it isn't placed (see FoodUse).
    float mouth_distance = -1;
    if (s.eat_by_hand && in_world && g_rowing.oar_of(holder) < 0 && g_view.hands[holder].valid && g_hmd_valid) {
        const Vec3 mouth = transform_point(g_hmd, {0, -0.09f, -0.06f});
        mouth_distance = g_morsel.distance(g_view.hands[holder].pose, mouth);
        if (mouth_distance < 0)
            mouth_distance = std::fmax(
                length(position_of(g_view.hands[holder].pose * translation(kPalm)) - mouth) - FoodUse::kPalm, 0.0f);
    }
    HeldState food_held;
    food_held.kind = in_world ? g_held_kind : "none";
    food_held.crouching = g_hytale_crouched;
    food_held.creative = g_creative;
    const bool was_at_mouth = g_food.at_mouth;
    const FoodUse::Out food =
        g_food.step(food_held, mouth_distance, use, crouch_grip, g_crouch_key, dt);
    if (food.at_mouth && !was_at_mouth)
        logf("Food at your mouth: %s", g_creative ? "Creative mode can't eat, so nothing is pressed"
                                       : food.wait ? "standing up to eat"
                                                   : "eating");
    g_stand_to_eat = food.stand;
    if (food.at_mouth) primary = use = false;
    if (food.wait) use = false;
    // A spyglass raised to your eye: the view zooms through a round lens,
    // and Hytale's own spyglass use (which reveals map markers) is held.
    bool scoping = false;
    if (in_world && g_held_kind == "spyglass" && g_rowing.oar_of(holder) < 0 && g_view.hands[holder].valid && g_hmd_valid && s.raise_spyglass) {
        const Vec3 local =
            transform_point(inverse_rigid(g_hmd), position_of(g_view.hands[holder].pose * translation(kPalm)));
        // Within a hand's width of the eye, in front of the face.
        scoping = length(Vec3{local.x, local.y + 0.03f, local.z + 0.06f}) < (g_scope > 0.5f ? 0.17f : 0.13f);
    }
    g_scope += ((scoping ? 1.0f : 0.0f) - g_scope) * std::fmin(1.0f, 10.0f * dt);
    if (g_scope < 0.01f) g_scope = 0;
    g_zoom = 1 + (s.spyglass_zoom - 1) * g_scope;
    // A shield raised in front of you blocks: your other hand with a shield
    // in the off-hand slot, or the item hand holding one. Hytale's guard is
    // its use button, held while the shield is up. Not with food in the item
    // hand: Hytale gives that button to the food first.
    bool blocking = false;
    if (s.raise_shield && in_world && g_hmd_valid && g_held_kind != "food" &&
        (g_shield_ready || g_held_kind == "shield")) {
        const int shield_hand = g_held_kind == "shield" ? holder : 1 - attack_hand;
        const HandView& hand = g_view.hands[shield_hand];
        if (hand.valid && g_rowing.oar_of(shield_hand) < 0 && !(g_two_hands && shield_hand != holder)) {
            const Vec3 local = transform_point(inverse_rigid(g_hmd), position_of(hand.pose * translation(kPalm)));
            // In front of your face or chest, not down at your side.
            static bool raised = false;
            const float ahead = raised ? 0.12f : 0.18f, low = raised ? -0.42f : -0.35f;
            raised = -local.z > ahead && local.y > low && std::fabs(local.x) < 0.4f;
            blocking = raised;
        }
    }
    // Using something turns Hytale's camera to what your hand points at
    // first, so blocks go where you point and arrows fly where the bow aims.
    const bool drawing = g_held_kind == "bow" && primary;
    // The camera is only on the target while the action needs it, since Hytale
    // draws only what it faces: a bow as its arrow leaves, a melee weapon or
    // something thrown as the button goes down and comes up.
    bool exact = !drawing || g_bow.letting_go;
    if (s.aim_actions_by_hand && in_world && aims_at_ends(g_held_kind) && g_throw.frames <= 0) {
        const HeldAim::Out first = g_held_primary.step(primary, g_act.pressing, g_act.ready, true);
        const HeldAim::Out second = g_held_use.step(use, g_act.pressing, g_act.ready, g_held_kind == "throw");
        primary = first.button;
        use = second.button;
        exact = first.exact || second.exact;
    } else {
        g_held_primary = g_held_use = HeldAim{};
    }
    // The camera belongs to the block you grabbed until Hytale has used it.
    const bool grabbed = in_world && g_hands_on.hand >= 0;
    if (grabbed) primary = use = false;
    bool interact = false;
    send_aim(s, drawing, primary || use || food.wait);
    Vec3 origin, direction;
    // Not with a glider, whose use opens it above your head.
    const bool act = s.aim_actions_by_hand && in_world && (primary || use) && g_hmd_valid &&
                     g_held_kind != "glider" && g_held_kind != "spyglass" && action_ray(s, drawing, origin, direction);
    if (grabbed) {
        if (!g_act.grab) g_act = HandAction{};
        g_act.grab = g_act.aiming = g_act.exact = true;
        g_act.direction = normalize(transform_direction(rotation_y(-g_yaw_offset), g_hands_on.look));
        interact = g_hands_on.press(g_act.ready);
        g_act.linger = kLinger;
    } else if (act) {
        const bool fresh = g_plugin_connected && g_aim_distance > 0 && GetTickCount64() - g_aim_at < 500;
        // A weapon swing's click turns to the mob its blade passed through.
        const bool swung = g_swing.click_frames > 0 && g_swing_look_valid && GetTickCount64() - g_swing_look_at < 600;
        // Look from Hytale's eye into the middle of what the hand's ray hits
        // (the plugin works that out in the world), else along the ray.
        // A drawn bow too: the plugin traces the bow's line, and the arrow
        // leaves from Hytale's eye toward what that line hits. Only while the
        // hand still points the way the plugin was asked about; after a fast
        // turn its distance goes along the ray as it points now.
        if (g_throw.frames > 0)
            g_act.direction = g_throw.direction;
        else if (swung)
            g_act.direction = normalize(transform_direction(rotation_y(-g_yaw_offset), g_swing_look));
        else if (fresh && g_aim_look_valid && aim_answer_fits(direction))
            g_act.direction = aim_look_now(direction);
        else if (fresh && g_held_kind != "bow")
            g_act.direction = normalize(origin + direction * (g_aim_distance / std::max(s.world_scale, 0.1f)) -
                                        position_of(g_hmd));
        else
            g_act.direction = direction;
        g_act.target = g_act.direction;
        // A held move leaps the way the camera looks.
        g_act.lunge = g_held_kind == "weapon" && g_attack_held > 0.3f && !swung;
        if (g_act.lunge) g_act.direction = lunge_way(g_act.target, transform_direction(g_hmd, {0, 0, -1}));
        // The camera still on the last shot's target starts over for this one.
        if (!g_act.aiming || g_act.grab || g_act.linger < kLinger) g_act.ready = g_act.pressing = false, g_act.waited = 0;
        g_act.grab = false;
        g_act.aiming = true;
        g_act.exact = exact;
        g_act.slack = g_act.lunge ? 0.05f : aim_slack(g_held_kind);
        g_act.linger = kLinger;
        // A bow draws first and only has to be on target when the arrow leaves.
        if (!g_act.pressing && (g_act.ready || drawing || ++g_act.waited > (shoots() ? 12 : 10))) g_act.pressing = true;
    } else if (g_act.aiming && in_world &&
               g_act.linger > (shoots() || charges(g_held_kind) ? 0.0f : kLinger - kSettle)) {
        // Hytale shoots or strikes a moment after the click, to wherever its
        // camera looks then: stay on the target until that's done.
        g_act.linger -= dt;
        g_act.exact = true;
        // It has leapt: the strike goes at the target.
        if (g_act.lunge && g_act.linger < kLinger - kLungeFor) g_act.direction = g_act.target;
        if (!g_act.grab && aimed_kind() && action_ray(s, false, origin, direction) && g_aim_look_valid && aim_answer_fits(direction))
            g_act.direction = aim_look_now(direction);
    } else {
        g_act = HandAction{};
    }
    if (g_throw.frames > 0) --g_throw.frames;
    const bool through = !g_act.aiming || g_act.pressing;
    if (through) {
        if (g_taps.primary > 0) --g_taps.primary;
        if (g_taps.use > 0) --g_taps.use;
    }
    g_item_charging = in_world && primary && through && g_held_kind != "bow";
    g_item_eating = in_world && g_held_kind == "food" && (food.eat || (use && through));
    const bool attacking = primary && through;
    if (attack_trigger.down) g_attack_trigger_at = GetTickCount64();
    if (g_swing.click_frames > 0) g_swing_clicked_at = GetTickCount64();
    if (in_world && strikes_by_trigger()) {
        // Hytale's word for it first: it knows of the strikes a held trigger
        // goes on making, and when a charged one goes off. Without it, as the
        // button gets to Hytale, or comes up for what strikes then.
        const uint64_t now = GetTickCount64();
        const bool by_trigger = now - g_attack_trigger_at < 700 && now - g_swing_clicked_at > 700;
        const bool waits = g_held_kind == "weapon" || g_held_kind == "spear" || g_held_kind == "staff";
        const bool down = attacking && !g_attack_down, up = !attacking && g_attack_down;
        bool shown = false;
        if (g_strike_line && by_trigger && !g_strike_streak.recent(0.3f))
            show_strike(s, attack_hand, g_strike_line == 2), shown = true;
        else if (by_trigger && !g_strike_streak.recent(0.1f) &&
                 (strike.struck || (!waits && down) ||
                  (up && !g_strikes_told && waits && (quick ? g_attack_held > 0.17f : g_attack_held < 0.35f))))
            show_strike(s, attack_hand, quick && up), shown = true;
        if (g_strike_hit && by_trigger && !shown) haptic(s, attack_hand, 0.06f, 90.0f, 0.9f);
    }
    g_strike_line = 0, g_strike_hit = false;
    g_attack_held = attacking ? (g_attack_down ? g_attack_held + dt : 0) : 0;
    g_attack_down = attacking;
    send_guard(s, in_world && !g_climb.moving() && !g_gliding && g_rowing.oar_of(0) < 0 && g_rowing.oar_of(1) < 0, dt);
    input::mouse_button(1, on_map ? map.left : attacking);
    g_blocking = in_world && (blocking || (use && through));
    input::mouse_button(3, on_map ? map.right : (use && through) || food.eat || blocking || scoping);
    // A light tick in the hand as you break or place in the world.
    if (g_world_frame && !pointer_mode && !context.menu_open) {
        const Pressed* triggers[2] = {&left_trigger, &right_trigger};
        for (int hand = 0; hand < 2; ++hand)
            if (triggers[hand]->pressed) haptic(s, hand, 0.012f, 200.0f, 0.3f);
    }

    const bool play = !context.menu_open;
    float mx, my;
    stick(move_stick, mx, my);
    if (on_map) mx = my = 0;  // it moves the map
    {
        // Teleporting, a push forward aims an arc instead of walking. Riding
        // and gliding are always steered with the stick.
        const bool can_teleport = s.move_mode == 1 && play && !pointer_mode && g_world_frame && g_world_aligned &&
                                  g_hmd_valid && g_plugin_connected && !g_mounted && !g_gliding && !g_climb.moving() &&
                                  moving_hand(s).valid;
        const TeleportStick::Out go = g_teleport.step(can_teleport, mx, my, s.deadzone, GetTickCount64());
        if (go.ask || go.jump) send_teleport(s, go.jump, go.id);
        if (!go.walk || g_climb.moving()) mx = my = 0;
    }
    {
        // In the world the stick walks where you look (or your other hand
        // points), even while Hytale's camera is still turning to catch up:
        // the push is turned into the camera's own facing before it becomes keys.
        Mat4 engine_view;
        Vec3 engine_forward, engine_position;
        const HandView& off_hand = g_view.hands[s.left_handed ? 1 : 0];
        const bool by_hand = s.move_with == 1 && off_hand.valid;
        // Riding, the stick steers what you ride as it is (A and D turn a
        // boat), whichever way you look.
        if (!g_mounted && g_world_frame && g_hmd_valid &&
            stereo::engine_camera(engine_view, engine_forward, engine_position)) {
            const Vec3 facing = by_hand ? transform_direction(off_hand.pose, {0, 0, -1})
                                        : transform_direction(g_hmd, {0, 0, -1});
            const float turn = MouseFollower::wrap(yaw_of(facing) + g_yaw_offset - yaw_of(engine_forward));
            rotate_stick(mx, my, turn, mx, my);
        }
    }
    MoveKeys move = play ? stick_to_keys(mx, my, s.deadzone) : MoveKeys{};
    g_stick_moving = move.forward || move.back || move.left || move.right;
    if (g_stick_moving) g_motion = std::fmax(g_motion, std::fmin(1.0f, std::sqrt(mx * mx + my * my)));
    const bool room_steps = play && !g_stick_moving && !g_mounted && !g_gliding && !g_row.rowing;
    if (room_steps) move = g_room_steps.keys;
    // The oars have the boat while a hand is on them, and until it has glided out.
    if (play && !pointer_mode && g_row.rowing) move = g_row.keys;
    // An open glider goes the way you hold it. The stick still flies it, too.
    bool dive = false;
    if (!g_gliding) {
        g_glider = {}, g_glide = {}, g_glide_keys = {};
    } else if (s.glider_lean && play && !pointer_mode && g_world_frame && g_hmd_valid) {
        const HandView& left = g_view.hands[0];
        const HandView& right = g_view.hands[1];
        const bool was_diving = g_glide.dive, was_braking = g_glide.brake;
        g_glide = left.valid && right.valid
                      ? g_glider.step(position_of(left.pose * translation(kPalm)),
                                      position_of(right.pose * translation(kPalm)),
                                      transform_direction(left.pose, {0, 0, -1}), transform_direction(right.pose, {0, 0, -1}),
                                      transform_direction(g_hmd, {0, 0, -1}), dt, s.glider_level)
                      : g_glider.lost();
        dive = g_glide.dive;
        if (dive != was_diving) {
            logf("Glider: %s, hands point %.0f degrees up", dive ? "diving" : "out of the dive",
                 g_glide.hands / GliderSteer::kDegree);
            for (int hand = 0; hand < 2; ++hand) haptic(s, hand, 0.04f, 90.0f, 0.5f);
        }
        if (g_glide.brake != was_braking)
            logf("Glider: %s, hands point %.0f degrees up", was_braking ? "flying on" : "slowing down",
                 g_glide.hands / GliderSteer::kDegree);
        g_yaw_offset = MouseFollower::wrap(g_yaw_offset - g_glide.turn * 75.0f * GliderSteer::kDegree * dt);
        g_motion = std::fmax(g_motion, std::fabs(g_glide.turn));
        Mat4 engine_view;
        Vec3 engine_forward, engine_position;
        if (!g_stick_moving && stereo::engine_camera(engine_view, engine_forward, engine_position)) {
            const float turn = MouseFollower::wrap(yaw_of(g_glide.ahead) + g_yaw_offset - yaw_of(engine_forward));
            move = g_glide_keys.step(turn, dt);
            // Without a key it slows down, and sinks as gently.
            if (g_glide.brake) move = {};
        }
    }
    input::key(s.key_forward, move.forward);
    input::key(s.key_back, move.back);
    input::key(s.key_left, move.left);
    input::key(s.key_right, move.right);
    float lx, ly;
    stick(turn_stick, lx, ly);
    const Pressed jump_button = boolean(g_actions.jump), back_button = boolean(g_actions.back),
                  inventory_button = boolean(g_actions.inventory), menu_button = boolean(g_actions.vr_menu);
    GripChord::Out chord;
    if (play && chord_world && !pointer_mode) {
        const unsigned face = (jump_button.pressed ? 1u : 0u) | (back_button.pressed ? 2u : 0u) |
                              (inventory_button.pressed ? 4u : 0u) | (menu_button.pressed ? 8u : 0u);
        chord = g_chord.step(right_grip, face, boolean(turn_click).pressed, lx, dt,
                             s.vr_keyboard && boolean(move_click).pressed, ly);
        if (chord.ability >= 0 || chord.pick_block || chord.rotate_block || chord.offhand || chord.keyboard)
            g_body.leave_be();
        // With the grip held at your hip, wait and see whether you pull something out.
        if (g_body.pulling >= 0) chord.interact = false;
        if (chord.keyboard) {
            open_keyboard(s, true);
            drop_controller_state();
            return;
        }
    } else {
        g_chord = GripChord{};
    }
    // Ability, rotate and pick presses are held a few frames so Hytale sees them.
    static int ability_frames[4] = {}, rotate_frames = 0, pick_frames = 0;
    if (chord.ability >= 0) ability_frames[chord.ability] = 4;
    g_signature_for = chord.ability >= 0 && g_held_kind == "weapon" ? 1.2f : std::fmax(g_signature_for - dt, 0.0f);
    // A crossbow pointed at the floor for a moment reloads (Ability 4), as a
    // real one is cocked with its front on the ground.
    {
        static float down_for = 0;
        static bool reload_armed = true;
        const HandView& bow = g_view.hands[item_hand(s)];
        const bool trigger = s.left_handed ? left_trigger.down : right_trigger.down;
        if (s.crossbow_floor_reload && play && !pointer_mode && g_world_frame && g_held_kind == "crossbow" &&
            bow.valid && !trigger) {
            const float y = normalize(transform_direction(bow.pose, {0, 0, -1})).y;
            down_for = y < -0.94f ? down_for + dt : 0;
            if (y > -0.7f) reload_armed = true;
            // Crouching tips it down by itself; that's not asking for a reload.
            // Nor is it while your other hand is already pulling the string.
            if (g_crouch_key || g_hytale_crouched || g_string_pull.holding) reload_armed = false;
            if (reload_armed && down_for > 0.4f) {
                reload_armed = false;
                ability_frames[3] = 4;
                haptic(s, item_hand(s), 0.15f, 60.0f, 0.7f);
            }
        } else {
            down_for = 0;
        }
    }
    // So does pulling its string all the way back.
    if (string_pull.locked && play) ability_frames[3] = 4;
    // Hytale loads an empty one when you pull its trigger, too.
    if (g_held_kind == "crossbow" && play && !pointer_mode &&
        (ability_frames[3] == 4 || (g_unloaded && (s.left_handed ? left_trigger : right_trigger).pressed)))
        g_reload_started = true;
    if (ability_frames[3] == 4) logf("Pressing Ability 4 (scancode %d)", s.key_ability4);
    if (chord.rotate_block) rotate_frames = 4;
    if (chord.pick_block) pick_frames = 4;
    g_offhand_key = s.key_offhand;
    if (chord.offhand) switch_offhand();
    if (s.key_offhand > 0) input::key(s.key_offhand, play && g_offhand_frames > 0);
    g_offhand_frames = std::max(0, g_offhand_frames - 1);
    {
        const int keys[5] = {s.key_ability1, s.key_ability2, s.key_ability3, s.key_ability4, s.key_rotate_block};
        const bool want[5] = {ability_frames[0] > 0, ability_frames[1] > 0, ability_frames[2] > 0,
                              ability_frames[3] > 0, rotate_frames > 0};
        // Two actions can share a key (Hytale's Ability 3 and Rotate Block are both R).
        for (int i = 0; i < 5; ++i) {
            if (keys[i] <= 0) continue;
            bool down = false;
            for (int j = 0; j < 5; ++j) down = down || (keys[j] == keys[i] && want[j]);
            input::key(keys[i], play && down);
        }
        for (int& f : ability_frames) f = std::max(0, f - 1);
        rotate_frames = std::max(0, rotate_frames - 1);
        input::mouse_button(2, on_map ? map.middle : play && pick_frames > 0);
        pick_frames = std::max(0, pick_frames - 1);
    }
    if (chord.ability >= 0 || chord.pick_block || chord.rotate_block || chord.offhand) {
        const int hand = s.left_handed ? 0 : 1;
        haptic(s, hand, 0.02f, 160.0f, 0.4f);
    }
    const bool jump_down = play && jump_button.down && !chord.modifier && !on_map;
    static int get_out_frames = 0;
    if (g_get_out.step(in_boat() && !pointer_mode, jump_down, dt)) {
        logf("Boat: getting out");
        haptic(s, 1, 0.06f, 110.0f, 0.7f);
        get_out_frames = 4;
    }
    input::key(s.key_jump, jump_down && !g_get_out.taken);
    // In menus (chests, furnaces) the right grip holds Shift, for shift-clicks.
    const bool shift = play && pointer_mode && boolean(g_actions.hotbar_next).down && !g_hands_on.holding[1];
    const Pressed sprint_button = boolean(move_click);
    if (s.toggle_sprint) {
        if (play && sprint_button.pressed) g_sprinting = !g_sprinting;
        if (!play || (!g_stick_moving && !g_row.rowing)) g_sprinting = false;
    }
    // Hytale's glider dives while Sprint is held.
    const bool rowing = g_row.rowing && !pointer_mode;
    const bool sprint =
        play && (dive || (rowing ? g_row.sprint : s.toggle_sprint ? g_sprinting : sprint_button.down));
    if (s.key_sprint == 225 /* left Shift */) {
        input::key(225, sprint || shift);
    } else {
        input::key(s.key_sprint, sprint);
        input::key(225, shift);
    }
    // A grip that misses an oar doesn't crouch.
    g_crouch_key = play && ((crouch_grip && !in_boat()) || g_crouch.down) && !g_stand_to_eat;
    input::key(s.key_crouch, g_crouch_key);
    // A light push walks slowly, and so does your character after your own steps
    // in your room, where that keeps closest to you.
    if (s.key_walk > 0) {
        const bool allowed = s.walk_softly && play && !pointer_mode && g_stick_moving && !sprint && !g_crouch_key &&
                             !g_mounted && !g_gliding;
        const bool soft = g_soft_walk.step(std::sqrt(mx * mx + my * my), s.deadzone, allowed);
        input::key_past_windows(s.key_walk, soft || (room_steps && s.walk_softly && g_room_steps.slow));
    }
    input::key(s.key_inventory, play && (g_pack_key || g_pack_key_frames > 0) && !chord.modifier && !on_map);
    take_first_steps(s, play && chord_world && !pointer_mode && !g_pack_open && !g_typing.up, g_stick_moving, std::fabs(lx) > 0.5f, dt);
    input::key(41 /* Escape */, play && back_button.down && !g_back_taken && !chord.modifier);
    // In the world the right grip interacts (opens benches, doors, chests,
    // mounts and dismounts): on a tap, or held on its own.
    // So does either grip at the block itself (see HandsOn). In a boat this key
    // gets you out, so a grip that misses an oar mustn't press it (see GetOut).
    const bool interacts = in_boat() ? get_out_frames > 0 : chord.interact || interact;
    input::key(s.key_interact, play && !pointer_mode && interacts);
    if (get_out_frames > 0) --get_out_frames;
    // A hotbar slot touched last frame: tap its number key.
    if (g_touch.key) {
        input::key(g_touch.key, play && g_touch.press_frames > 0);
        if (g_touch.press_frames > 0) {
            --g_touch.press_frames;
        } else {
            g_touch.key = 0;
        }
    }

    if (g_world_frame && !pointer_mode && chord.modifier) {
        // The grip holds the stick for Rotate Block; it doesn't turn you.
        g_snap_armed = g_flick_armed = false;
        g_scroll = 0;
    } else if (g_world_frame && !pointer_mode) {
        // In the world your head aims; the stick turns your body.
        const float x = stick_curve(lx, s.deadzone);
        const float pi = 3.14159265f;
        if (s.turn_mode == 1) g_motion = std::fmax(g_motion, std::fabs(x));
        if (s.turn_mode == 1) {
            g_yaw_offset -= x * s.smooth_speed * pi / 180.0f * dt;
        } else if (std::fabs(lx) > 0.7f && g_snap_armed) {
            g_yaw_offset -= (lx > 0 ? 1.0f : -1.0f) * s.snap_degrees * pi / 180.0f;
            g_snap_armed = false;
            g_vignette = std::fmax(g_vignette, s.vignette);  // a short dim over the jump
        } else if (std::fabs(lx) < 0.35f) {
            g_snap_armed = true;
        }
        g_yaw_offset = MouseFollower::wrap(g_yaw_offset);
        // Flick up or down for the previous or next hotbar slot.
        if (std::fabs(ly) > 0.7f && std::fabs(ly) > std::fabs(lx) && g_flick_armed) {
            input::wheel(ly > 0 ? 1 : -1);
            g_flick_armed = false;
        } else if (std::fabs(ly) < 0.35f) {
            g_flick_armed = true;
        }
        g_scroll = 0;
    } else if (!pointer_mode) {
        int dx = 0, dy = 0;
        g_look.add(stick_curve(lx, s.deadzone) * s.look_speed * dt, -stick_curve(ly, s.deadzone) * s.look_speed * dt * 0.6f,
                   dx, dy);
        input::mouse_move(dx, dy);
        g_scroll = 0;
    } else if (on_map) {
        g_scroll = 0;
        input::wheel(map.wheel);
    } else {
        g_scroll += stick_curve(ly, s.deadzone) * 10.0f * dt;
        const int clicks = static_cast<int>(g_scroll);
        g_scroll -= static_cast<float>(clicks);
        input::wheel(clicks);
    }
}

}  // namespace

void request_start() {
    const State current = g_state;
    if (current == State::Starting || current == State::Running) return;
    g_stop_requested = false;
    g_state = State::Starting;
    set_status("Starting SteamVR...");
    if (g_worker) CloseHandle(g_worker);
    g_worker = CreateThread(nullptr, 0, start_worker, nullptr, 0, nullptr);
    if (!g_worker) {
        g_state = State::Failed;
        set_status("Couldn't start the VR thread.");
    }
}

void request_stop() {
    if (g_state == State::Failed) {
        g_state = State::Off;
        set_status("VR is off");
        return;
    }
    g_stop_requested = true;
}

State state() { return g_state; }

std::string status_text() {
    std::lock_guard lock(g_text_mutex);
    return g_status;
}

std::string headset_name() {
    std::lock_guard lock(g_text_mutex);
    return g_headset;
}

void recenter() { g_recenter = true; }
void force_world() { g_force_world = true; }
void open_chat() { g_open_chat = GetTickCount64() + 1500; }
Radial radial() {
    Radial out;
    if (g_offhand_radial.open) {
        out.open = true;
        out.hover = g_offhand_radial.hover;
        for (const std::string& name : g_offhand.names) out.labels.push_back(name.empty() ? "Empty" : two_lines(name));
        out.labels.push_back("Nothing");
        out.marked = g_offhand.active >= 0 && !g_offhand.names[g_offhand.active].empty()
                         ? g_offhand.active
                         : static_cast<int>(g_offhand.names.size());
        out.middle = !g_offhand.any()   ? "Fill these\nin your\ninventory"
                     : !g_offhand.shows ? "Your item\ntakes both\nhands"
                     : out.hover < 0    ? "Push the\nright stick"
                                        : "Let go of\nthe stick\nto pick";
    } else if (g_radial.open) {
        out.open = true;
        out.hover = g_radial.hover;
        for (const RadialAction slice : radial_slices(g_context.settings->radial_shown))
            out.labels.push_back(kRadialLabels[static_cast<int>(slice)]);
        out.middle = out.hover < 0 ? "Push the\nright stick" : "Let go\nto pick";
    }
    return out;
}
bool take_menu_button() { return g_menu_button.exchange(false); }
bool plugin_connected() { return g_plugin_connected; }
std::string plugin_mismatch() {
    const std::lock_guard lock(g_text_mutex);
    return release_mismatch(HVR_VERSION, g_plugin_release);
}
int eye_pixels() { return g_gl_ready ? g_eye_pixels.load() : 0; }

void begin_frame(const FrameContext& context) {
    g_context = context;
    if (g_state != State::Running) {
        stereo::disable();
        return;
    }
    if (g_stop_requested) {
        shutdown_now();
        return;
    }
    if (!g_gl_ready) {
        uint32_t width = 0, height = 0;
        ::vr::VRSystem()->GetRecommendedRenderTargetSize(&width, &height);
        bool ok = g_scene.init();
        for (EyeTarget& eye : g_eyes) ok = ok && eye.resize(static_cast<int>(width), static_cast<int>(height));
        if (!ok) {
            set_status("Couldn't set up VR rendering. See %LOCALAPPDATA%\\HytaleVR\\logs\\hytalevr.log.");
            shutdown_now();
            g_state = State::Failed;
            return;
        }
        logf("Eye targets %ux%u", width, height);
        g_eye_pixels = static_cast<int>(width * height);
        g_gl_ready = true;
        QueryPerformanceCounter(&g_last_frame);
    }
    set_vsync_override(context.settings->vsync_off_in_vr);
}

namespace {

Mat4 eye_view(int eye) {
    const ::vr::HmdMatrix34_t e = ::vr::VRSystem()->GetEyeToHeadTransform(eye == 0 ? ::vr::Eye_Left : ::vr::Eye_Right);
    return inverse_rigid(g_hmd * from_rows34(e.m));
}

Mat4 eye_projection_near(int eye) {
    Mat4 p = from_rows44(::vr::VRSystem()->GetProjectionMatrix(eye == 0 ? ::vr::Eye_Left : ::vr::Eye_Right, 0.05f, 200.0f).m);
    // Zoom narrows each eye's view about its own middle.
    if (g_zoom > 1.001f)
        for (int c = 0; c < 4; ++c) p.at(0, c) *= g_zoom, p.at(1, c) *= g_zoom;
    return p;
}

void submit(int eye, GLuint texture) {
    ::vr::Texture_t t{reinterpret_cast<void*>(static_cast<uintptr_t>(texture)), ::vr::TextureType_OpenGL, ::vr::ColorSpace_Gamma};
    const ::vr::EVRCompositorError error = ::vr::VRCompositor()->Submit(eye == 0 ? ::vr::Eye_Left : ::vr::Eye_Right, &t);
    static int logged = 0;
    if (error != ::vr::VRCompositorError_None && logged < 20) {
        ++logged;
        logf("SteamVR refused the %s eye's frame (texture %u, error %d)", eye == 0 ? "left" : "right", texture,
             static_cast<int>(error));
    }
}

// Copies a world eye image into the headset-sized eye target, which SteamVR
// is known to accept, and submits that.
void submit_world(int eye, GLuint fbo, int width, int height) {
    EyeTarget& target = g_eyes[eye];
    glr.glBindFramebuffer(gl::READ_FRAMEBUFFER, fbo);
    glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, target.fbo());
    glr.glDisable(gl::SCISSOR_TEST);
    glr.glBlitFramebuffer(0, 0, width, height, 0, 0, target.width(), target.height(), gl::COLOR_BUFFER_BIT, gl::LINEAR);
    submit(eye, target.texture());
}

// Leaves the hotbar, or the health bar with it, out of the HUD in front of you.
void cut_hud(const Settings& s, bool may) {
    g_view.hud_cut = may && s.hud_bottom != 0;
    const float high = s.hotbar_bottom - s.hotbar_top;
    g_view.hud_cut_uv[0] = s.hotbar_left;
    g_view.hud_cut_uv[1] = 1.0f - s.hotbar_bottom;  // the HUD texture's origin is its bottom
    g_view.hud_cut_uv[2] = s.hotbar_right - s.hotbar_left;
    g_view.hud_cut_uv[3] = s.hud_bottom == 1 ? high * kHotbarPart : high;
}

// The hotbar floats just above the hand that doesn't attack and turns to face you.
// The mod draws it itself (see show_hand_hotbar) once the plugin has said what's in
// it; without the plugin it's a piece of the HUD.
bool own_hotbar() { return g_plugin_connected && g_hotbar.known(); }
void place_hotbar(const Settings& s) {
    const HandView& hand = g_view.hands[s.left_handed ? 1 : 0];
    // With the inventory, a chest or another of Hytale's screens open it's in the
    // way, and that part of the HUD is a piece of the screen. In front of our own
    // menu it only shows while you change how it looks.
    g_show_hotbar = g_context.menu_open ? std::fmax(g_show_hotbar - g_frame_dt, 0.0f) : 0.0f;
    const bool playing = g_context.game_relative && !g_context.menu_open;
    g_hand_hotbar = s.hotbar_on_hand && hand.valid && (playing || g_show_hotbar > 0);
    cut_hud(s, s.hotbar_on_hand && hand.valid && playing);
    if (g_pack_open) g_hand_hotbar = false;  // the pack has its own
    g_view.hotbar = g_hand_hotbar && !own_hotbar();
    if (!g_hand_hotbar) {
        g_touch.finger = {};
        g_touch.hidden = true;
        return;
    }
    const float u0 = s.hotbar_left, u1 = s.hotbar_right;
    const float v0 = 1.0f - s.hotbar_bottom, v1 = 1.0f - s.hotbar_top;  // the HUD texture's origin is its bottom
    g_view.hotbar_uv[0] = u0;
    g_view.hotbar_uv[1] = v0;
    g_view.hotbar_uv[2] = u1 - u0;
    g_view.hotbar_uv[3] = v1 - v0;
    const float window_aspect = g_context.render_aspect > 0
                                    ? g_context.render_aspect
                                    : 16.0f / 9.0f;
    const float aspect = (u1 - u0) * window_aspect / (v1 - v0);
    const Vec3 at = position_of(hand.pose) + Vec3{0, s.hotbar_height, 0};
    // Face the eye: the quad's +Z points from the panel to your head.
    const Vec3 back = normalize(g_view.eye - at);
    Vec3 up{0, 1, 0};
    if (std::fabs(dot(up, back)) > 0.98f) up = {0, 0, 1};
    const Vec3 right = normalize(cross(up, back));
    const Vec3 true_up = cross(back, right);
    Mat4 m;
    m.at(0, 0) = right.x, m.at(1, 0) = right.y, m.at(2, 0) = right.z;
    m.at(0, 1) = true_up.x, m.at(1, 1) = true_up.y, m.at(2, 1) = true_up.z;
    m.at(0, 2) = back.x, m.at(1, 2) = back.y, m.at(2, 2) = back.z;
    m.at(0, 3) = at.x, m.at(1, 3) = at.y, m.at(2, 3) = at.z;
    const float unit = s.hotbar_width / HotbarBoard::kUnits;
    g_view.hotbar_model = m * hvr::scale(own_hotbar() ? Vec3{HotbarBoard::kWide * unit, HotbarBoard::kHigh * unit, 1}
                                                      : Vec3{s.hotbar_width, s.hotbar_width / aspect, 1});
    if (g_wrist_first) {
        g_view.hotbar = g_hand_hotbar = false;
        g_touch.finger = {};
        g_touch.hidden = true;
        return;
    }

    // A fingertip (the other controller's tip) within a few centimeters of a slot picks it.
    const int finger_hand = s.left_handed ? 0 : 1;
    const HandView& finger = g_view.hands[finger_hand];
    int slot = -1;
    if (s.touch_hotbar && finger.valid && playing) {
        const Vec3 local = transform_point(inverse(g_view.hotbar_model), position_of(finger.pose));
        if (on_hotbar(local.x, local.y, local.z)) slot = own_hotbar() ? HotbarBoard::slot_at(local.x + 0.5f) : hotbar_slot(local.x + 0.5f);
        // The off hand's only shows what's in it. Hands brush past it all the
        // time, and its menu takes over the stick; the radial menu opens that.
        if (slot == kOffhandSlot) slot = -1;
    }
    // With both hands on a weapon or a bow's string, the hotbar only gets in the way.
    const bool hands_full = g_two_hands || g_bow.nocked || g_bow.drawn || g_offhand_radial.open || g_radial.open;
    // Nor does a finger that was already there when it came back pick anything.
    slot = g_touch.finger.step(slot, hands_full || g_touch.hidden, g_frame_dt);
    g_touch.hidden = !playing;
    if (slot >= 0) {
        press_slot(slot);
        haptic(s, finger_hand, 0.02f, 160.0f, 0.4f);
    }
}

// How many shots are left, beside the bow, crossbow or gun in your hand. The
// picture is only drawn again when the count changes.
void place_ammo(const Settings& s) {
    static AmmoPicture picture;
    static std::string shown;
    static uint64_t serial = 0;
    const int main = item_hand(s);
    const HandView& hand = g_view.hands[main];
    g_view.ammo = false;
    if (!s.show_ammo || !hand.valid || g_gliding || g_pack_open) return;
    const std::string text = ammo_text(g_held);
    if (text.empty()) return;
    if (const std::string key = text + (ammo_out(g_held) ? "!" : ""); key != shown) {
        shown = key;
        logf("Ammo: %s shows %s", g_held.kind.c_str(), text.c_str());
        picture = draw_ammo(text, ammo_out(g_held));
        ++serial;
    }
    // Along the weapon itself, which both hands may be steering; a bow faces where its hand does.
    const Vec3 ahead = aimed_kind() && g_grip_pose_valid[main] ? transform_direction(g_grip_pose[main], {0, 0, 1})
                                                               : transform_direction(hand.pose, {0, 0, -1});
    g_view.ammo = true;
    g_view.ammo_picture = &picture;
    g_view.ammo_serial = serial;
    g_view.ammo_model = ammo_place(position_of(hand.pose * translation(kPalm)), ahead,
                                   transform_direction(hand.pose, {0, 1, 0}), main == 1, g_view.eye, picture);
}

// Health, stamina, mana and the time of day, while you look at the back of the wrist
// the hotbar floats over. Call after place_hotbar.
void place_wrist(const Settings& s) {
    static WristLook look;
    static WristFace face;
    static AmmoPicture picture;
    static uint64_t serial = 0;
    const int side = s.left_handed ? 1 : 0;
    const HandView& hand = g_view.hands[side];
    const WristFace now = wrist_face(g_held);
    // Never over a menu or the map, nor while that hand is busy.
    const bool may = s.wrist_display && hand.valid && g_hmd_valid && !now.empty() && g_context.game_relative &&
                     !g_context.menu_open && !g_two_hands && !g_bow.nocked && !g_bow.drawn && !g_gliding &&
                     !g_offhand_radial.open && !g_radial.open;
    // Reaching for the hotbar brings that back.
    const HandView& other = g_view.hands[1 - side];
    const bool reaching = (g_hand_hotbar || g_wrist_first) && other.valid &&
                          length(position_of(other.pose) - position_of(g_view.hotbar_model)) < 0.18f;
    const Mat4 palm = hand.placed ? hand.palm : hand.pose * translation(kPalm);
    const WristSpot wrist = wrist_spot(palm, side == 0, g_view.arm_scale);
    const bool was = look.on;
    const float shown = look.step(wrist, g_hmd, may && !reaching, g_frame_dt);
    g_view.wrist = shown > 0;
    if (!g_view.wrist) {
        g_wrist_first = false;
        return;
    }
    if (look.on && !was) logf("Wrist: health %d, stamina %d, mana %d, minute %d", now.health, now.stamina, now.mana, now.minutes);
    if (!(now == face) || !serial) {
        face = now;
        picture = draw_wrist(face);
        ++serial;
    }
    g_view.wrist_picture = &picture;
    g_view.wrist_serial = serial;
    g_view.wrist_model = wrist_place(wrist, g_hmd, s.wrist_width * (0.6f + 0.4f * shown), picture);
    // The hotbar makes way until you look elsewhere, so the two don't take turns.
    g_wrist_first = g_wrist_first || (g_hand_hotbar && in_the_way(g_view.hotbar_model, g_view.wrist_model, g_view.eye));
    if (g_wrist_first) g_view.hotbar = g_hand_hotbar = false;
}

// The HUD floats ahead of you and catches up when you look well away.
void place_hud(const Settings& s, bool force) {
    const Vec3 head = position_of(g_hmd);
    const Vec3 forward = transform_direction(g_hmd, {0, 0, -1});
    const float head_yaw = yaw_of(forward);
    const float off = std::fabs(MouseFollower::wrap(head_yaw - g_hud_panel.yaw));
    if (force || !g_hud_placed || off > 0.6f) {
        g_hud_panel = place_screen(head, forward, s.hud_distance, s.hud_width, g_context.render_aspect > 0
                                       ? g_context.render_aspect
                                       : 16.0f / 9.0f,
                                   -0.1f);
        g_hud_placed = true;
    } else {
        // Keep size and distance live from the menu.
        const Vec3 flat = normalize({-std::sin(g_hud_panel.yaw), 0, -std::cos(g_hud_panel.yaw)});
        const float aspect = g_context.render_aspect > 0 ? g_context.render_aspect : g_hud_panel.width / g_hud_panel.height;
        g_hud_panel.width = s.hud_width;
        g_hud_panel.height = s.hud_width / aspect;
        g_hud_panel.center = {head.x + flat.x * s.hud_distance, g_hud_panel.center.y, head.z + flat.z * s.hud_distance};
    }
}

// --- Held items drawn from their own models ---

// The item in each hand as it's drawn now.
struct ItemInHand {
    std::shared_ptr<const items::Loaded> loaded;  // null: Hytale draws it, or there's none
    held::ItemState state;
    CrossbowString string;
    std::vector<blocky::Vertex> mesh, next;
    uint64_t serial = 0;
    bool main = false;  // the hotbar's item, not the off hand's
    float guard = 0;    // 0..1: how far it's turned to block
    float thrown = 0;   // 0..1: how far it's turned to be thrown
    GripEdit edit;      // where you moved its grips to
} g_items[2];

// Meters per unit of an item's model, and of the hand in those units.
float item_unit(const Settings& s) { return 0.7f * s.item_size / 64.0f / std::max(s.world_scale, 0.1f); }
float fist_unit(const Settings& s) { return g_view.arm_scale / item_unit(s); }

// The hand's item axes with the item straight up out of it, in the palm's frame.
Mat4 upright_hold(const Settings& s, int hand) { return translation(hold_point(s, hand)) * rotation_y(3.14159265f); }

// An item's axes in the frames the grips use (see EyeSetup::grip): +z up out
// of the fist, or for something pointed, +z ahead with its top at -y.
Mat4 item_to_grip(const held::HeldItem& item) {
    Mat4 m;
    for (int i = 0; i < 3; ++i) m.at(i, i) = 0;
    if (item.aimed) {
        m.at(0, 0) = -1, m.at(1, 1) = -1, m.at(2, 2) = 1;
    } else {
        m.at(1, 0) = 1, m.at(2, 1) = 1, m.at(0, 2) = 1;
    }
    return m;
}

// An item's units in centimeters, as in a GripEdit.
float edit_unit(const Settings& s) { return 100.0f * item_unit(s) / std::max(s.item_size, 0.01f); }

// Your change to an item's grip, fit to where the mod holds it now.
GripEdit item_edit(const Settings& s, const held::HeldItem& item) {
    return keep_place(grip_edit(s.item_grips, item_fix_key(item.info.id)), item.regrip * edit_unit(s), item.raised * edit_unit(s));
}

// Your change to how an item sits in your hand: its axes in the fist's.
Mat4 edited_hold(const Settings& s, const GripEdit& edit) {
    return rotation_x(-edit.tilt * 3.14159265f / 180.0f) * translation(edit.grip * (-0.01f * s.item_size));
}

// Finds which hands hold an item we can draw, and puts their grips where its
// own model says. Hytale's drawing of them is hidden; it stays for the rest.
void take_items(const Settings& s, stereo::EyeSetup& setup, int main) {
    const float unit = fist_unit(s), degrees = 3.14159265f / 180.0f;
    std::shared_ptr<const items::Loaded> now[2];
    g_dual = false;
    if (s.real_items && setup.hytale_hand) {
        const int off = 1 - main;
        now[main] = items::held(0, unit);
        g_dual = now[main] && now[main]->item.info.dual;
        const bool both = stereo::offhand_item(), nothing = items::state(0) == items::Ready::Nothing;
        // Two daggers are one item in both hands, whatever is in the off hand's
        // slot: Hytale leaves that out too. A shield or torch is its own.
        if (g_dual)
            now[off] = now[main];
        else if (items::state(1) == items::Ready::Nothing)
            now[off] = both ? now[main] : nullptr;
        else if (both || nothing)
            now[off] = items::held(1, unit);
    }
    for (int hand = 0; hand < 2; ++hand) {
        ItemInHand& in = g_items[hand];
        if (!setup.grip_valid[hand]) now[hand] = nullptr;
        if (in.loaded != now[hand]) in.state = {}, in.string = {}, in.guard = in.thrown = 0, in.loaded = now[hand];
        in.main = hand == main || (in.loaded && in.loaded == now[main]);
        setup.own_item[hand] = in.loaded != nullptr;
        if (!in.loaded) continue;
        const held::HeldItem& item = in.loaded->item;
        // Out of a closed fist things lean ahead a little; what's pointed or
        // rests on the hand goes straight.
        const float lean = (item.aimed || item.rests ? 0.0f : 30.0f) + s.grip_tilt;
        const Mat4 axes = setup.palm[hand] * translation(hold_point(s, hand)) * rotation_x(-lean * degrees) *
                          rotation_y(s.grip_turn * degrees + 3.14159265f);
        in.edit = item_edit(s, item);
        setup.grip[hand] = axes * edited_hold(s, in.edit) * inverse_rigid(item_to_grip(item));
    }
    if (const auto& held = g_items[main].loaded) {
        const float k = item_unit(s) * std::max(s.world_scale, 0.1f);
        setup.own_reach = held->item.reach * k;
        setup.own_tail = held->item.tail * k;
        setup.own_model = item_fix_key(held->item.info.id);
    }
}

// Where on the item in your main hand your hands go, in its item axes (meters).
struct GripPlaces {
    bool known = false;
    int key = 0;             // its number in item_grips
    bool aimed = false;      // pointed ahead, else up out of the fist
    Mat4 to_grip;            // its item axes to the grip's
    GripEdit edit;
    Vec3 fist;               // your main hand's fist
    bool takes_second = false;  // your other hand can hold it
    bool slides = false;     // anywhere along the handle, else from one place to the other
    Vec3 from, to;
    Vec3 second_base, spot_base;  // before your own changes
    bool has_spot = false;   // a bow's string, or where a crossbow is reloaded
    Vec3 spot;
    Vec3 bore;               // the front of the barrel
    float tip = 0, tail = 0;
} g_places;
int g_show_areas = 0;  // frames left to show every area, for the menu

void find_places(const Settings& s, stereo::EyeSetup& setup, int main) {
    GripPlaces& p = g_places;
    p = GripPlaces{};
    g_other_known = false;
    if (g_show_areas > 0) --g_show_areas;
    if (!s.hytale_hand || g_gliding || !setup.grip_valid[main] || g_held_kind == "none") return;
    const ItemInHand& in = g_items[main];
    const float size = s.item_size, cm = 0.01f * size, unit = item_unit(s);
    const float ws = std::max(s.world_scale, 0.1f);
    p.aimed = in.loaded ? in.loaded->item.aimed : aimed_kind();
    if (in.loaded) {
        const held::HeldItem& item = in.loaded->item;
        p.key = item_fix_key(item.info.id);
        p.edit = in.edit;
        p.to_grip = item_to_grip(item);
        p.tip = item.reach * unit, p.tail = item.tail * unit;
        p.bore = item.bore * unit;
        if (item.has_second) p.from = item.second_from * unit, p.to = item.second_to * unit;
        p.slides = !item.has_second;
        if (item.has_spot) p.has_spot = true, p.spot = item.spot * unit;
    } else {
        // Hytale's own drawing, turned to stand like the models do.
        p.key = stereo::held_item_model();
        p.edit = grip_edit(s.item_grips, p.key);
        const bool arms = s.character_arms && avatar::ready();
        for (int i = 0; i < 3; ++i) p.to_grip.at(i, i) = 0;
        if (!p.aimed) p.to_grip.at(1, 0) = p.to_grip.at(2, 1) = p.to_grip.at(0, 2) = 1;
        else if (!arms) p.to_grip.at(0, 0) = p.to_grip.at(2, 2) = -1, p.to_grip.at(1, 1) = 1;
        else if (g_held_kind == "crossbow") p.to_grip.at(0, 0) = p.to_grip.at(1, 1) = -1, p.to_grip.at(2, 2) = 1;
        else p.to_grip.at(1, 0) = p.to_grip.at(2, 2) = 1, p.to_grip.at(0, 1) = -1;
        p.tip = stereo::held_item_reach() / ws, p.tail = stereo::held_item_tail() / ws;
        p.bore = {0, 0.06f * size, p.tip};
        p.slides = !p.aimed;
        if (p.aimed) p.from = {0, -0.05f * size, 0.35f * p.tip}, p.to = {0, -0.05f * size, 0.75f * p.tip};
        setup.grip[main] = setup.grip[main] * p.to_grip * edited_hold(s, p.edit) * inverse_rigid(p.to_grip);
    }
    if (g_held_kind == "bow") {
        if (!p.has_spot) p.has_spot = true, p.spot = {0, 0, -0.15f * size};
        if (in.loaded) p.spot.y += s.bow_grip * size;  // it moves with the bow
    } else if (g_held_kind == "crossbow") {
        if (!p.has_spot && p.tip > 0) p.has_spot = true, p.spot = {0, -reload_spot(p.tip).y, reload_spot(p.tip).z};
    } else {
        p.has_spot = false;
    }
    p.spot_base = p.spot;
    p.spot = p.spot + p.edit.spot * cm;
    p.fist = p.edit.grip * cm;
    // Which items your other hand can hold: by what they are, unless the mod or you say.
    const std::string& kind = g_held_kind;
    p.takes_second = kind == "weapon" || kind == "spear" || kind == "staff" || kind == "tool" ||
                     kind == "farm" || p.aimed;
    if (in.loaded && in.loaded->item.info.vr.second >= 0) p.takes_second = in.loaded->item.info.vr.second == 1;
    if (p.edit.second != GripEdit::Auto) p.takes_second = p.edit.second == GripEdit::Always;
    if (kind == "bow") p.takes_second = false;  // that hand has the string
    // Along the handle by itself; at one place once you've moved it, or on a
    // handle with no room for a second hand.
    if (p.slides) {
        float at = 0.12f;
        const bool room = p.tip > 0 && off_hand_spot(-0.001f, 0.6f * size, p.tip - p.fist.y, p.tail + p.fist.y, at);
        p.from = p.to = {0, p.fist.y + at, 0};
        p.slides = room && !p.edit.second_moved();
    }
    p.second_base = (p.from + p.to) * 0.5f;
    const Vec3 along = p.aimed ? Vec3{0, 0, 1} : Vec3{0, 1, 0};
    const Vec3 moved = p.edit.second_at * cm, longer = along * (p.edit.second_longer * cm * 0.5f);
    p.from = p.from + moved - longer, p.to = p.to + moved + longer;
    p.known = true;
    if (g_view.hands[1 - main].valid) {
        const Mat4 axes = g_hmd * setup.grip[main] * p.to_grip;
        g_other_at = transform_point(inverse_rigid(axes), hand_point(s, 1 - main));
        g_other_known = true;
    }
}

// A yellow mark where your other hand goes besides holding the item: a bow's
// string, or over a crossbow's stock, to take its string and pull it back for
// Hytale's own reload. Both with the trigger. The crossbow's shows while it's empty,
// and with arrows still in it once you point it down or bring that hand near.
void mark_spot(const Settings& s, const stereo::EyeSetup& setup, int main) {
    static bool near_string = false;
    const GripPlaces& p = g_places;
    const int off = 1 - main;
    const bool bow = g_held_kind == "bow";
    g_view.reload_area = 0;
    g_view.reload_label = false;
    g_reload_near = g_string_known = false;
    if (!g_world_frame || !p.known || !p.has_spot || !g_other_known) return;
    const Mat4 axes = g_hmd * setup.grip[main] * p.to_grip;
    const Vec3 size = Vec3{0.05f, bow ? 0.12f : 0.05f, bow ? 0.05f : 0.1f};
    g_view.reload_area_model = axes * translation(p.spot) * scale(size);
    const float apart = length(g_other_at - p.spot);
    if (bow) {
        g_string_at = transform_point(inverse_rigid(g_view.hands[main].pose), transform_point(axes, p.spot));
        g_string_known = true;
        const bool in_reach = apart < kStringReach && !g_bow.nocked && !g_bow.drawn;
        if (in_reach && !near_string) haptic(s, off, 0.015f, 160.0f, 0.25f);
        near_string = in_reach;
        if (!g_bow.nocked && !g_bow.drawn)
            g_view.reload_area = in_reach ? 1.0f : 0.6f * std::clamp((0.55f - apart) / 0.2f, 0.0f, 1.0f);
    } else if (!s.crossbow_string_reload || g_shield_ready) {
        near_string = false;
    } else if (g_string_pull.holding) {
        g_reload_near = near_string = true;
    } else if (g_two_hands) {
        // Both hands hold it: only show where one has to go next.
        near_string = false;
        if (g_can_reload && g_unloaded) g_view.reload_area = 0.6f;
    } else {
        g_reload_near = g_can_reload && apart < 0.14f;
        if (g_reload_near && !near_string) haptic(s, off, 0.015f, 160.0f, 0.25f);
        near_string = g_reload_near;
        if (g_can_reload) {
            const bool lowered = normalize(transform_direction(axes, {0, 0, 1})).y < -0.5f;
            g_view.reload_area = g_reload_near             ? 1.0f
                                 : g_unloaded || lowered ? 0.6f
                                                         : 0.6f * std::clamp((0.35f - apart) / 0.15f, 0.0f, 1.0f);
        }
    }
    // The mark alone doesn't say what it's for.
    static const AmmoPicture word = draw_ammo("Reload", false);
    if (!bow && g_can_reload && g_unloaded && g_view.reload_area > 0) {
        g_view.reload_label = true;
        g_view.reload_picture = &word;
        g_view.reload_label_model = reload_place(transform_point(axes, p.spot), transform_direction(axes, {0, 0, 1}),
                                                 position_of(g_hmd), word);
    }
    if (g_show_areas > 0) g_view.reload_area = 1;
}

// Where your other hand's fist belongs on the item, for where that hand is.
Vec3 second_place(const Settings& s, Vec3 hand) {
    const GripPlaces& p = g_places;
    float along = 0;
    // From your main hand, which you may have moved along the handle.
    const float at = p.fist.y;
    if (p.slides && off_hand_spot(hand.y - at, 0.6f * s.item_size, p.tip - at, p.tail + at, along)) return {0, at + along, 0};
    return nearest_on(p.from, p.to, hand);
}

// Both hands on an item: hold your other hand's grip button on the yellow
// area and both hands point it. It turns about your main hand, from the way
// that hand held it when you took hold, so nothing jumps.
void two_hand_grip(const Settings& s, stereo::EyeSetup& setup, int main) {
    static Vec3 held;       // where your other hand took hold, in the item's axes
    static float ease = 0;  // 0..1: how much of the way both hands have it
    static float slide = 0;  // how far your main hand goes up a short handle meanwhile
    static SteadyAim steady;
    static int steady_key = 0;
    const GripPlaces& p = g_places;
    const int off = 1 - main;
    g_view.hands[0].glow = g_view.hands[1].glow = 0;
    g_view.grip_area = 0;
    const bool can = s.two_hand_grip && p.known && p.takes_second && g_other_known && !item_in_both();
    if (!can) g_two_hands = g_two_hand_near = false, ease = 0;
    if (!p.known) steady = SteadyAim{};
    if (!p.known || (!can && !p.aimed)) return;
    Mat4 axes = g_hmd * setup.grip[main] * p.to_grip;
    if (can) {
        const Vec3 place = second_place(s, g_other_at);
        const float apart = length(g_other_at - place);
        // Your other hand near its place lights up; its grip button takes hold
        // there, and letting go of the button lets go of the item.
        const bool in_reach = apart < (g_two_hand_near ? 0.15f : 0.12f) && length(g_other_at - p.fist) > 0.04f &&
                              !g_reload_near && !g_two_hands;
        if (in_reach && !g_two_hand_near) haptic(s, off, 0.015f, 160.0f, 0.25f);
        if (g_grab.took && g_two_hand_near && !g_two_hands) {
            g_two_hands = true;
            // Where your hand is, brought most of the way onto the item.
            const Vec3 aside = g_other_at - place;
            held = place + aside * std::min(1.0f, 0.04f / std::max(length(aside), 1e-4f));
            slide = p.slides && place.y < p.fist.y ? handle_slide(p.tail + p.fist.y) : 0;
            haptic(s, off, 0.04f, 120.0f, 0.5f);
        }
        if (!g_grab.holding) g_two_hands = false;
        g_two_hand_near = in_reach && !g_two_hands;
        g_view.hands[off].glow = g_two_hands ? 1.0f : in_reach ? 0.5f : 0.0f;
        // The yellow area shows as that hand comes near and brightens within
        // reach. On a handle it slides along with the hand.
        const bool showing = g_show_areas > 0;
        if (!g_two_hands && (showing || !g_reload_near)) {
            g_view.grip_area = in_reach || showing ? 1.0f : 0.6f * std::clamp((0.3f - apart) / 0.15f, 0.0f, 1.0f);
            const Vec3 middle = p.slides ? place : (p.from + p.to) * 0.5f;
            const float thick = 0.06f * s.item_size;
            const float span = p.slides ? kOffHandSpot : length(p.to - p.from) + 0.06f;
            g_view.grip_area_model = axes * translation(middle) *
                                     scale(p.aimed ? Vec3{thick, thick, span} : Vec3{thick, span, thick});
        }
        ease = g_two_hands ? std::min(ease + g_frame_dt / 0.12f, 1.0f) : std::max(ease - g_frame_dt / 0.12f, 0.0f);
        const Vec3 other = hand_point(s, off), up{0, slide * ease, 0};
        axes = axes * translation(Vec3{} - up);
        axes = point_with_both(axes, p.fist + up, held + up, other, ease * two_hand_weight(length(g_other_at - p.fist)));
    }
    if (p.aimed) {
        // What shoots is steadied, held with one hand or both.
        if (steady_key != p.key) steady = SteadyAim{}, steady_key = p.key;
        const Vec3 way = normalize(transform_direction(axes, {0, 0, 1})), at = transform_point(axes, p.fist);
        axes = translation(at) * turn_toward(way, steady.step(way, g_frame_dt)) * translation(Vec3{} - at) * axes;
    }
    setup.grip[main] = inverse_rigid(g_hmd) * axes * inverse_rigid(p.to_grip);
}

// The streak behind each blade, along the item as it's drawn. It shows for a
// swing that hits nothing too, and for a tool's.
void step_trails(const Settings& s, int main) {
    static SwingTrail trails[2];
    for (int hand = 0; hand < 2; ++hand) {
        float tip = 0;
        if (hand == main) tip = g_places.known && !g_places.aimed ? g_places.tip : 0;
        else if (g_items[main].loaded ? g_items[hand].loaded == g_items[main].loaded
                                      : item_in_both() && !g_shield_ready)
            tip = g_places.tip;  // a dagger in each hand
        const bool swings = swings_to_hit() && g_held_kind != "none" && g_held_kind != "shield";
        if (!s.swing_trail || !swings || tip < 0.1f || !g_grip_pose_valid[hand] || !g_context.game_relative ||
            g_context.menu_open || g_gliding) {
            trails[hand].clear();
            g_view.trails[hand].clear();
            continue;
        }
        const Mat4& grip = g_grip_pose[hand];
        // The tip goes faster than the hand, so it takes more to show than to hit.
        trails[hand].step(transform_point(grip, {0, 0, 0.35f * tip}), transform_point(grip, {0, 0, tip}),
                          1.3f * s.swing_speed, g_frame_dt);
        trails[hand].build(g_view.trails[hand]);
    }
    // An attack with the trigger, from the hand it was pulled with toward what
    // the hand points at. A blade's own length, or an arm's for a fist.
    Vec3 from, way;
    const bool other_fist = g_strike_hand != main && g_held_kind == "none";
    if (s.swing_trail && !g_context.menu_open && g_context.game_relative &&
        (other_fist ? swing_ray(g_strike_hand, false, from, way) : action_ray(s, false, from, way))) {
        const float blade = !other_fist && g_places.known && !g_places.aimed ? g_places.tip : 0;
        g_strike_streak.step(from, way, std::clamp(blade, 0.5f, 1.2f), g_frame_dt, g_view.strike);
    } else {
        g_strike_streak.clear();
        g_view.strike.clear();
    }
}

// The line something pointed shoots along, for the next frame's clicks.
void note_barrel(const stereo::EyeSetup& setup, int main) {
    const GripPlaces& p = g_places;
    // Without your character's arms, how Hytale's drawing points isn't known.
    g_barrel.known = p.known && p.aimed && g_view.hands[main].valid && (g_items[main].loaded || (g_view.character_arms && avatar::ready()));
    if (!g_barrel.known) return;
    const Mat4 axes = g_hmd * setup.grip[main] * p.to_grip, &hand = g_view.hands[main].pose;
    const Vec3 from = transform_point(axes, {p.bore.x, p.bore.y, 0});
    const Vec3 way = normalize(transform_direction(axes, {0, 0, 1}));
    g_barrel.muzzle = transform_point(axes, p.bore);
    g_barrel.both = g_two_hands;
    g_barrel.from = g_two_hands ? from - position_of(hand) : transform_point(inverse_rigid(hand), from);
    g_barrel.way = g_two_hands ? way : transform_direction(inverse_rigid(hand), way);
}

// Where the food in your hand is, as it's drawn, for bringing it to your mouth.
void find_food(const Settings& s, const stereo::EyeSetup& setup, int main) {
    g_morsel = Morsel{};
    const Mat4 to_hand = inverse_rigid(g_view.hands[main].pose);
    if (g_held_kind != "food" || !g_hmd_valid || !setup.grip_valid[main]) return;
    if (const auto& loaded = g_items[main].loaded) {
        const held::HeldItem& item = loaded->item;
        const float unit = item_unit(s);
        g_morsel.set(to_hand * g_view.items[main].model * scale(Vec3{1, 1, 1} * (1 / unit)), item.bounds.low * unit,
                     item.bounds.high * unit, !item.rests, item.fist_top * unit);
    } else if (g_places.known && g_places.tip > 0) {
        // Hytale's own drawing: only how far it goes up and down is known.
        const float wide = 0.04f * s.item_size;
        g_morsel.set(to_hand * g_hmd * setup.grip[main] * g_places.to_grip, {-wide, -g_places.tail, -wide},
                     {wide, g_places.tip, wide}, stereo::held_item_slender(), wide);
    }
}

// How the item is right now: charging, being eaten, a crossbow's string back.
void step_item(const Settings& s, ItemInHand& in, int hand, float dt) {
    held::ItemState& state = in.state;
    state.time += dt;
    if (!in.main) return;
    if (g_item_charging) {
        state.charging = std::fmax(state.charging, 0.0f) + dt;
        state.released = -1;
    } else if (state.charging >= 0) {
        state.charging = -1;
        state.released = 0;
    } else if (state.released >= 0) {
        state.released += dt;
    }
    state.eating = g_item_eating ? std::fmax(state.eating, 0.0f) + dt : -1;
    if (in.loaded->item.info.kind != "crossbow") return;
    // Older plugins only say whether it's empty.
    const int arrows = g_held.max_loaded > 0 ? g_held.loaded : g_unloaded ? 0 : 1;
    const CrossbowString::Out string = in.string.step(arrows, g_reload_started, g_held.endless || g_held.spare != 0, dt,
                                                         g_string_pull.holding ? g_string_pull.back : -1.0f);
    g_reload_started = false;
    state.cocked = in.string.back;
    state.arrow = in.string.arrow;
    state.glow = in.string.glow;
    if (string.notch) {
        haptic(s, hand, 0.015f, 120.0f, 0.15f + 0.3f * in.string.back);
        if (g_string_pull.holding) haptic(s, 1 - hand, 0.015f, 120.0f, 0.25f + 0.4f * in.string.back);
    }
    if (string.locked) haptic(s, hand, 0.05f, 180.0f, 0.9f);
    if (string.loaded) haptic(s, hand, 0.02f, 200.0f, 0.4f);
}

// Puts an item's mesh in the view, placed by its item axes (standing space).
void show_item(const Settings& s, int hand, const Mat4& axes) {
    ItemInHand& in = g_items[hand];
    const held::HeldItem& item = in.loaded->item;
    held::pose_item(item, in.state, in.next);
    // Most items never move: only what changed goes to the graphics card.
    if (!in.serial || in.next.size() != in.mesh.size() ||
        std::memcmp(in.next.data(), in.mesh.data(), in.next.size() * sizeof(blocky::Vertex)) != 0) {
        in.mesh.swap(in.next);
        in.serial = g_item_mesh_serial++;
    }
    const float unit = item_unit(s);
    ItemView& view = g_view.items[hand];
    view.shown = true;
    view.model = axes * scale({unit, unit, unit});
    view.mesh = &in.mesh;
    view.mesh_serial = in.serial;
    view.rgba = item.rgba.data();
    view.width = item.width, view.height = item.height;
    view.texture_serial = in.loaded->serial;
}

// Turns a hand's fist (and grows it) to close around something whose item
// axes are these, standing space.
void close_fist(const Settings& s, int hand, const Mat4& palm, const Mat4& axes, float size) {
    HandView& view = g_view.hands[hand];
    view.placed = true;
    view.palm = palm;
    view.fist = inverse_rigid(palm) * axes * scale({size, size, size}) * inverse_rigid(upright_hold(s, hand));
}

// Draws the items in your hands, once the grips are final, with the fingers
// around them.
void draw_items(const Settings& s, stereo::EyeSetup& setup, int main) {
    const float unit = item_unit(s);
    if (!g_items[main].loaded || !g_items[main].loaded->item.bow) g_arrow_rest_known = false;
    g_thrown_for = std::fmax(g_thrown_for - g_frame_dt, 0.0f);
    for (int hand = 0; hand < 2; ++hand) {
        ItemInHand& in = g_items[hand];
        if (!in.loaded) continue;
        const held::HeldItem& item = in.loaded->item;
        step_item(s, in, hand, g_frame_dt);
        // The fist's own axes; the item sits in it where you moved it to.
        const Mat4 moved = edited_hold(s, in.edit);
        Mat4 axes = g_hmd * setup.grip[hand] * item_to_grip(item) * inverse_rigid(moved);
        const Mat4 palm = g_view.hands[hand].pose * translation(kPalm);
        // Blocking with a shield if there's one, else with the weapon.
        const Mat4 fist = axes;
        const bool shield = item.info.kind == "shield";
        const bool guard = s.guard_pose && g_blocking && !g_two_hands &&
                           (shield || (!g_shield_ready && in.main && guards(item.info.kind, item.info.id)));
        in.guard = std::clamp(in.guard + (guard ? 1.0f : -1.0f) * g_frame_dt / 0.12f, 0.0f, 1.0f);
        if (in.guard > 0) {
            const float eased = in.guard * in.guard * (3 - 2 * in.guard);
            const Vec3 ahead = level_ahead(g_hmd);
            axes = shield ? guard_shield(axes, ahead, eased) : guard_blade(axes, ahead, hand == 1, eased);
            setup.grip[hand] = inverse_rigid(g_hmd) * axes * moved * inverse_rigid(item_to_grip(item));
        }
        const bool winding = hand == main && g_throw_arm.winding();
        in.thrown = std::clamp(in.thrown + (winding ? 1.0f : -1.0f) * g_frame_dt / 0.15f, 0.0f, 1.0f);
        if (winding) g_view.hands[hand].glow = 0.6f;
        if (in.thrown > 0 && item.info.kind == "spear") {
            const float eased = in.thrown * in.thrown * (3 - 2 * in.thrown);
            axes = throwing_pose(axes, transform_direction(g_hmd, {0, 0, -1}), eased);
            setup.grip[hand] = inverse_rigid(g_hmd) * axes * moved * inverse_rigid(item_to_grip(item));
        }
        // On its way: your hand is empty until the next one.
        if (hand == main && g_thrown_for > 0) {
            in.thrown = 0;
            continue;
        }
        Mat4 mesh = axes * moved;
        if (item.bow && hand == main) {
            const HandView& string = g_view.hands[1 - hand];
            const Vec3 grip = position_of(axes);
            const Vec3 at = hand_point(s, 1 - hand), fingers = drawn_string(grip, at);
            in.state.nocked = g_bow.nocked && string.valid;
            in.state.fetched = g_bow.carrying && string.valid;
            if (in.state.nocked) {
                // The arrow points from your fingers past the bow hand. A
                // string barely pulled doesn't turn the bow much yet.
                const Vec3 pull = grip - fingers;
                const float turned = std::clamp((length(pull) - 0.05f) / 0.12f, 0.0f, 1.0f);
                if (turned > 0) {
                    const Vec3 z = normalize(transform_direction(axes, {0, 0, 1}) * (1 - turned) + normalize(pull) * turned);
                    Vec3 y = transform_direction(axes, {0, 1, 0});
                    y = y - z * dot(y, z);
                    if (length(y) > 0.05f) {
                        y = normalize(y);
                        const Vec3 x = cross(y, z);
                        const Vec3 columns[3] = {x, y, z};
                        for (int c = 0; c < 3; ++c)
                            axes.at(0, c) = columns[c].x, axes.at(1, c) = columns[c].y, axes.at(2, c) = columns[c].z;
                    }
                }
                setup.grip[hand] = inverse_rigid(g_hmd) * axes * moved * inverse_rigid(item_to_grip(item));
            }
            mesh = axes * moved * translation({0, s.bow_grip * s.item_size, 0});
            if (in.state.nocked) {
                in.state.nock = transform_point(inverse_rigid(mesh), fingers) * (1 / unit);
                g_arrow_rest = transform_point(inverse_rigid(g_view.hands[hand].pose),
                                               transform_point(mesh, held::arrow_rest(item) * unit));
                g_arrow_rest_known = true;
                // The limbs bend as far as Hytale has drawn, so you see a shot
                // gain its strength even when you pull faster than that. They
                // are all the way back, and the string lights up, at full strength.
                // Pulled further, your hand stays on the string where it stopped.
                HandView& pulling = g_view.hands[1 - hand];
                pulling.placed = true;
                pulling.palm = translation(fingers - at) * pulling.pose * translation(kPalm);
                pulling.fist = Mat4{};
                in.state.draw = std::min(std::clamp(length(grip - fingers) / kFullPower, 0.0f, 1.0f), g_bow.power());
            }
            if (in.state.fetched) {
                in.state.nock = transform_point(inverse_rigid(mesh), at) * (1 / unit);
                in.state.arrow_way = transform_direction(inverse_rigid(mesh),
                                                         normalize(transform_direction(string.pose, {0, 0, -1})));
            }
            const float lit = g_bow.full() ? 1.0f : 0.0f;
            in.state.glow = in.state.nocked ? in.state.glow + (lit - in.state.glow) * std::fmin(1.0f, 15.0f * g_frame_dt) : 0.0f;
        }
        // Turned around from the menu.
        const int fix = item_fix(s.item_fixes, item_fix_key(item.info.id));
        if (fix & 1) mesh = mesh * (item.aimed ? rotation_z(3.14159265f) : rotation_y(3.14159265f));
        if (fix & 2) mesh = mesh * rotation_x(3.14159265f);
        show_item(s, hand, mesh);
        // Hytale's effects on it, a gun's muzzle flash moved to its barrel.
        setup.own_place[hand] = inverse_rigid(g_hmd) * mesh * scale({unit, unit, unit}) *
                                translation({0, held::flash_shift(item), 0}) * item.hold;
        setup.own_placed[hand] = true;
        // A shield turns around its handle inside the fist.
        close_fist(s, hand, palm, shield ? fist : axes, item.fist);
    }
    // Your other hand on a two-handed item slides onto it.
    const int off = 1 - main;
    if (!g_two_hands || !g_items[main].loaded || g_items[off].loaded || !g_view.hands[off].valid) return;
    const held::HeldItem& item = g_items[main].loaded->item;
    const Mat4 axes = g_hmd * setup.grip[main] * item_to_grip(item);
    Mat4 palm = g_view.hands[off].pose * translation(kPalm);
    const Vec3 point = transform_point(palm, hold_point(s, off));
    const Vec3 at = second_place(s, transform_point(inverse_rigid(axes), point));
    Mat4 around;
    if (item.aimed) {
        // Under a crossbow's stock or a barrel.
        around = axes * translation(at);
    } else {
        around = held::fist_on_bar(transform_point(axes, at), transform_direction(axes, {0, 1, 0}),
                                   transform_direction(palm, {0, 0, -1}));
    }
    palm = translation(position_of(around) - point) * palm;
    close_fist(s, off, palm, around, item.fist);
}

// --- At the anvil ---

// The item axes of something held upright in a hand, as take_items has them, standing space.
Mat4 upright_in(const Settings& s, int hand) {
    const float degrees = 3.14159265f / 180.0f;
    return g_view.hands[hand].pose * translation(kPalm) * translation(hold_point(s, hand)) *
           rotation_x(-(30.0f + s.grip_tilt) * degrees) * rotation_y(s.grip_turn * degrees + 3.14159265f);
}

bool holds_hammer(int hand) {
    const auto& held = g_items[hand].loaded;
    return held && g_items[hand].main && held->item.info.id.rfind("Tool_Hammer", 0) == 0;
}

Vec3 hammer_head(const Settings& s, int hand) {
    const auto held = holds_hammer(hand) ? g_items[hand].loaded : items::loose(g_anvil.hammer, fist_unit(s));
    const float reach = held ? held->item.reach * item_unit(s) : 0.35f;
    return transform_point(upright_in(s, hand), {0, reach * 0.9f, 0});
}

// An item that isn't in a hand, as it's drawn. Nothing on it moves, so its mesh is made once.
struct DrawnItem {
    std::shared_ptr<const items::Loaded> loaded;
    std::vector<blocky::Vertex> mesh;
    blocky::Bounds bounds;
    uint64_t serial = 0;
};

using DrawnItems = std::map<std::string, DrawnItem>;  // by the plugin's description
DrawnItems g_anvil_items;  // while there's something on the anvil
DrawnItems g_gear_items;   // on your body

const DrawnItem* drawn_item(DrawnItems& items, const Settings& s, const std::string& json) {
    DrawnItem& item = items[json];
    // Kept here once it's loaded, so it stays whatever else comes and goes.
    if (item.loaded && std::fabs(item.loaded->fist_unit - fist_unit(s)) < 0.01f * fist_unit(s)) return &item;
    const auto loaded = items::loose(json, fist_unit(s));
    if (!loaded) return nullptr;
    item.loaded = loaded;
    held::pose_item(loaded->item, held::ItemState{}, item.mesh);
    item.bounds = blocky::bounds_of(item.mesh);
    item.serial = g_item_mesh_serial++;
    return &item;
}

void view_item(const DrawnItem& item, const Mat4& model, ItemView& view) {
    view.shown = true;
    view.model = model;
    view.mesh = &item.mesh;
    view.mesh_serial = item.serial;
    view.rgba = item.loaded->item.rgba.data();
    view.width = item.loaded->item.width, view.height = item.loaded->item.height;
    view.texture_serial = item.loaded->serial;
}

// The bar you laid down is out of your hand, and the bench's tool is in it.
void hold_at_anvil(const Settings& s, stereo::EyeSetup& setup, int main) {
    if (g_anvil.bar_down() && g_anvil_place.metal && setup.hytale_hand) {
        g_view.items[main].shown = g_view.hands[main].placed = false;
        setup.own_item[main] = true;  // so Hytale doesn't draw it there either
    }
    for (int hand = 0; hand < 2; ++hand) {
        if (!g_anvil.holding[hand] || !g_view.hands[hand].valid) continue;
        const DrawnItem* hammer = drawn_item(g_anvil_items, s, g_anvil.hammer);
        if (!hammer) continue;
        const float unit = item_unit(s);
        const Mat4 axes = upright_in(s, hand);
        const held::HeldItem& item = hammer->loaded->item;
        const GripEdit edit = item_edit(s, item);
        view_item(*hammer, axes * edited_hold(s, edit) * scale({unit, unit, unit}), g_view.items[hand]);
        close_fist(s, hand, g_view.hands[hand].pose * translation(kPalm), axes, item.fist);
    }
}

// What hangs on your body (see body_gear.h), brighter where a hand can take it.
// Call after show_anvil, which starts the list of loose items.
void show_gear(const Settings& s) {
    std::erase_if(g_gear_items, [](const auto& kept) {
        return std::find(std::begin(g_carried_items), std::end(g_carried_items), kept.first) == std::end(g_carried_items);
    });
    if (!s.body_grab || !s.show_gear || !g_hotbar.known() || !g_hmd_valid || !g_body_facing.have || g_gliding ||
        !g_context.game_relative || g_context.menu_open || g_scope > 0)
        return;
    const int main_hand = s.left_handed ? 0 : 1;
    int slots[kBodyPlaces];
    slots_on_body(s, slots);
    const Mat4 body = body_frame(g_hmd, g_body_facing.yaw);
    for (int place = 0; place < kBodyPlaces; ++place) {
        const int slot = slots[place];
        // What's in your hand isn't on your belt.
        if (slot < 0 || slot >= 9 || slot == g_hotbar.active) continue;
        const std::string& json = g_carried_items[slot];
        const DrawnItem* item = json.empty() || json == "{}" ? nullptr : drawn_item(g_gear_items, s, json);
        if (!item) continue;
        bool close = false;
        for (int hand = 0; hand < 2; ++hand)
            close = close || (!g_pack_open && (hand == main_hand || is_shoulder(place)) && g_view.hands[hand].valid &&
                              body_place(on_body(g_hmd, g_body_facing.yaw, position_of(g_view.hands[hand].pose)),
                                         main_hand, s.hip_drop) == place);
        LooseItem hung;
        view_item(*item,
                  body * gear_pose(item->loaded->item.info.kind, item->bounds, item_unit(s), place, main_hand, s.hip_drop),
                  hung.view);
        hung.light = close ? 1.5f : 1.0f;
        g_view.loose.push_back(hung);
    }
}

// The mod's own hotbar over your hand, where place_hotbar put it. Call after
// show_gear, which lets go of items you no longer carry.
void show_hand_hotbar(const Settings& s) {
    static AmmoPicture back, front;
    static uint64_t back_serial = 0, front_serial = 0;
    static int back_kind = -1;
    static HotbarFace face;
    static std::string named;       // what was out last
    static float name_left = 0;     // seconds its name still shows
    static float missing[kOffhandSlot + 1] = {};  // seconds an item had no model
    SceneView::Hotbar& bar = g_view.own_hotbar;
    bar.shown = g_hand_hotbar && own_hotbar();
    const int active = g_hotbar.active;
    const std::string out = active >= 0 && active < static_cast<int>(g_hotbar.items.size())
                                ? std::to_string(active) + g_hotbar.items[static_cast<size_t>(active)].name : "";
    if (out != named) named = out, name_left = 2.5f;
    name_left = std::fmax(0.0f, name_left - g_frame_dt);
    if (!bar.shown) return;

    const float unit = s.hotbar_width / HotbarBoard::kUnits;
    const Mat4 middle = g_view.hotbar_model *
                        hvr::scale({1 / (HotbarBoard::kWide * unit), 1 / (HotbarBoard::kHigh * unit), 1});  // in meters
    HotbarFace now;
    now.active = active;
    now.stacks = g_stacks;
    if (name_left > 0 && !out.empty()) now.name = out.substr(1);
    bar.items.resize(kOffhandSlot + 1);
    int new_ones = 0;
    for (int slot = 0; slot <= kOffhandSlot; ++slot) {
        LooseItem& in = bar.items[static_cast<size_t>(slot)];
        in = {};
        const std::string& json = g_carried_items[slot];
        const bool empty = json.empty() || json == "{}";
        const auto have = g_gear_items.find(json);
        const bool loaded = have != g_gear_items.end() && have->second.loaded;
        // They take a few frames to appear, not one long one.
        const DrawnItem* item = empty || (!loaded && ++new_ones > 2) ? nullptr : drawn_item(g_gear_items, s, json);
        missing[slot] = empty || item ? 0 : missing[slot] + g_frame_dt;
        if (!item) {
            if (missing[slot] < 1.5f) continue;
            const std::vector<std::string>& hand = g_offhand.names;
            if (slot < static_cast<int>(g_hotbar.items.size())) now.unseen[slot] = g_hotbar.items[static_cast<size_t>(slot)].name;
            else if (slot == kOffhandSlot && g_offhand.active >= 0 && g_offhand.active < static_cast<int>(hand.size()))
                now.unseen[slot] = hand[static_cast<size_t>(g_offhand.active)];
            continue;
        }
        // Nearly flat, so they don't stand out of it when you look from the side.
        const float room = (slot == active ? 64.0f : 56.0f) * unit;
        view_item(*item, middle * translation(HotbarBoard::middle(slot) * unit + Vec3{0, 0, 0.2f * room}) *
                             hvr::scale({1, 1, 0.25f}) * in_pocket(item->bounds, room), in.view);
        // Hytale puts the off hand's away while a weapon takes both.
        in.light = slot == kOffhandSlot && !g_offhand.shows ? 0.45f : 1.15f;
    }
    const int kind = g_carried_items[kOffhandSlot].empty() || g_carried_items[kOffhandSlot] == "{}";
    if (kind != back_kind) back_kind = kind, back = draw_hotbar_board(kind != 0), ++back_serial;
    if (!front_serial || !(now == face)) face = now, front = draw_hotbar_face(face), ++front_serial;
    bar.model = g_view.hotbar_model;
    bar.back = &back, bar.back_serial = back_serial;
    bar.front = &front, bar.front_serial = front_serial;
}

// The oars, where your hands or the boat have them. Call after show_anvil,
// which starts the list of loose items.
void show_oars(const Settings& s) {
    if (!s.row_boats || !g_plugin_connected || !g_held.boat || !g_hmd_valid || !have_oars(s)) return;
    // This frame's boat, which has moved on since the oars were worked out.
    if (!stereo::own_boat(g_boat.body)) return;
    // Until Hytale's are gone there would be four.
    if (!g_oars_hidden && g_rowing.holder[0] < 0 && g_rowing.holder[1] < 0) return;
    const Mat4 boat = boat_in_room(s);
    for (int oar = 0; oar < 2; ++oar) {
        LooseItem drawn;
        drawn.view.shown = true;
        drawn.view.model = boat * oar_frame(g_rowing.oars[oar], oar);
        drawn.view.mesh = &g_oars.mesh[oar];
        drawn.view.mesh_serial = g_oars.serial[oar];
        drawn.view.rgba = g_oars.loaded->item.rgba.data();
        drawn.view.width = g_oars.loaded->item.width, drawn.view.height = g_oars.loaded->item.height;
        drawn.view.texture_serial = g_oars.texture;
        drawn.light = g_rowing.reach(0) == oar || g_rowing.reach(1) == oar ? 1.4f : 1.0f;
        g_view.loose.push_back(drawn);
    }
}

// How to get out, over the bow. Call after show_anvil, which starts these lists.
void show_way_out(const Settings& s) {
    if (!in_boat() || !g_boat.found || !g_hmd_valid || !g_context.game_relative || g_context.menu_open) return;
    // Out of the way while you row or go somewhere, except at first.
    const bool new_here = GetTickCount64() - g_boarded_at < 8000;
    const bool busy = g_rowing.oar_of(0) >= 0 || g_rowing.oar_of(1) >= 0 || std::fabs(g_boat.speed) > 1;
    const bool holding = g_get_out.taken;
    if (busy && !new_here && !holding) return;
    static AmmoPicture pictures[2];
    static uint64_t serials[2] = {};
    AmmoPicture& picture = pictures[holding];
    if (!serials[holding]) {
        picture = draw_sign("Hold to get out", holding ? SignLook::Over : SignLook::Plain, "A");
        serials[holding] = (1ull << 40) + g_item_mesh_serial++;  // unlike the anvil's and the backpack's
    }
    if (picture.width <= 0 || picture.height <= 0) return;
    const Mat4 boat = boat_in_room(s);
    const float high = 0.09f / std::max(s.world_scale, 0.1f);
    LooseLabel label;
    label.model = label_place(transform_point(boat, {0, 0.95f, 1.5f}), transform_direction(boat, {0, 0, 1}),
                              {high * static_cast<float>(picture.width) / static_cast<float>(picture.height), high, 1}, g_view.eye);
    label.picture = &picture;
    label.serial = serials[holding];
    g_view.loose_labels.push_back(label);
}

// What greets you in your first world (see FirstSteps): a list of the controls
// that stands before you, and comes along when you turn away or walk off.
FirstSteps g_first_steps;
bool g_first_steps_up = false;
Mat4 g_first_steps_at;

// Call before the back button does anything in Hytale.
void take_first_steps(const Settings& s, bool playing, bool stick_moves, bool stick_turns, float dt) {
    static float away = 0;
    const bool was = g_first_steps_up;
    g_first_steps_up = s.first_steps && s.controller_input && playing && g_hmd_valid;
    if (!g_first_steps_up) return;
    const Vec3 eye = position_of(g_hmd), ahead = transform_direction(g_hmd, {0, 0, -1}), off = position_of(g_first_steps_at) - eye;
    const float yaw = yaw_of(ahead), flat = std::sqrt(off.x * off.x + off.z * off.z);
    const bool lost = flat < 0.5f || flat > 1.8f || off.x * -std::sin(yaw) + off.z * -std::cos(yaw) < 0.6f * flat;
    away = lost ? away + dt : 0;
    if (!was || away > 0.7f) {
        away = 0;
        g_first_steps_at = translation(eye + Vec3{-std::sin(yaw), -0.28f, -std::cos(yaw)} * 1.15f) * rotation_y(yaw) * rotation_x(-0.24f);
    }
    const bool grip = boolean(g_actions.hotbar_next).down;
    const bool now[FirstSteps::kSteps] = {stick_moves,
                                          stick_turns,
                                          boolean(g_actions.jump).down && !grip,
                                          boolean(s.left_handed ? g_actions.secondary : g_actions.primary).down || g_swing.click_frames > 0,
                                          boolean(s.left_handed ? g_actions.primary : g_actions.secondary).down,
                                          grip,
                                          boolean(g_actions.inventory).down,
                                          boolean(g_actions.vr_menu).down};
    const bool close = boolean(g_actions.back).pressed && !grip && !g_back_taken;
    if (close) g_back_taken = true;
    if (!g_first_steps.step(now, close, dt)) return;
    logf("First steps: %s", close ? "closed" : "all done");
    g_first_steps_up = false;
    app::settings().first_steps = false;
    app::settings_changed();
}

void show_first_steps(const Settings& s) {
    static std::string written;
    static AmmoPicture picture;
    static uint64_t serial = 0;
    if (!g_first_steps_up || g_pack_open || g_radial.open || g_offhand_radial.open) return;
    static std::string type;
    static uint64_t looked = 0;
    if (const uint64_t now = GetTickCount64(); !looked || now - looked > 3000) {
        looked = now;
        const auto hand = ::vr::VRSystem()->GetTrackedDeviceIndexForControllerRole(::vr::TrackedControllerRole_RightHand);
        char name[64] = {};
        if (hand != ::vr::k_unTrackedDeviceIndexInvalid)
            ::vr::VRSystem()->GetStringTrackedDeviceProperty(hand, ::vr::Prop_ControllerType_String, name, sizeof(name));
        if (*name) type = name;
    }
    const std::vector<PanelLine> lines = g_first_steps.lines(controller_names(type, s.swap_sticks, s.left_handed), s.backpack && g_plugin_connected);
    if (const std::string key = panel_key(lines); key != written) {
        written = key;
        picture = draw_panel(lines);
        serial = (1ull << 40) + g_item_mesh_serial++;  // unlike the anvil's and the backpack's
    }
    if (picture.width <= 0 || picture.height <= 0) return;
    const PanelSize size = panel_size(lines);
    const float pixel = 0.0015f;
    LooseLabel label;
    label.model = g_first_steps_at * scale(Vec3{pixel * static_cast<float>(size.columns), pixel * static_cast<float>(size.rows), 1});
    label.picture = &picture;
    label.serial = serial;
    g_view.loose_labels.push_back(label);
}

// Your hands close around the oars they hold, with nothing else in them.
void hold_oars(const Settings& s, stereo::EyeSetup& setup) {
    if (!g_boat.found) return;
    const Mat4 boat = boat_in_room(s);
    for (int hand = 0; hand < 2; ++hand) {
        const int oar = g_rowing.oar_of(hand);
        if (oar < 0 || !g_view.hands[hand].valid) continue;
        g_view.items[hand].shown = false;
        setup.own_item[hand] = true;  // so Hytale doesn't draw it there either
        Vec3 along = normalize(transform_direction(boat, g_rowing.oars[oar].inward(oar)));
        if (dot(along, transform_direction(upright_in(s, hand), {0, 1, 0})) < 0) along = along * -1.0f;
        const Mat4 around =
            held::fist_on_bar(transform_point(boat, g_rowing.oars[oar].handle(oar)), along,
                              transform_direction(g_view.hands[hand].pose, {0, 0, -1}));
        close_fist(s, hand, around * inverse_rigid(upright_hold(s, hand)), around, 1);
    }
}

// With your backpack open your hands are free for it: what they hold is out of the way.
void empty_hands_for_pack(stereo::EyeSetup& setup) {
    if (!g_pack_open) return;
    for (int hand = 0; hand < 2; ++hand) {
        g_view.items[hand].shown = g_view.hands[hand].placed = false;
        if (setup.hytale_hand) setup.own_item[hand] = true;  // so Hytale doesn't draw it there either
        const bool busy = g_pack.holding_bag[hand] || g_pack.carry[hand].count > 0;
        g_view.hands[hand].glow = busy ? 1.0f : g_pack.over[hand] >= 0 || g_pack.over_sign[hand] >= 0 ? 0.5f : 0.0f;
    }
    g_view.grip_area = g_view.reload_area = 0;
}

// The open backpack: the bag, its pockets, what's in them and what your hands
// have out. Call after show_anvil, which starts the list of loose items.
void show_pack(const Settings& s) {
    struct Written {
        AmmoPicture picture;
        uint64_t serial;
    };
    static std::map<std::string, Written> labels;
    static uint64_t label_serial = 1ull << 40;  // apart from the anvil's
    static DrawnItems items;
    static const std::vector<uint8_t> leather = draw_pockets();
    static const uint64_t leather_serial = 1ull << 40;
    static std::vector<blocky::Vertex> squares;
    static uint64_t squares_serial = 0, squares_layout = 0;
    static int squares_active = -2;
    if (labels.size() > 400) labels.clear();
    if (items.size() > 300) items.clear();
    if (!g_pack_open || !g_hmd_valid || !g_pack.known) return;
    // It's yours to look into at night, too.
    const float light = std::fmax(1.0f, 0.55f / std::fmax(g_light, 0.05f));
    const float size = g_pack.size();
    int new_ones = 0;
    const auto drawn = [&](const std::string& json) -> const DrawnItem* {
        if (json.empty() || json == "{}") return nullptr;
        // A full pack takes a few frames to appear, not one long one.
        const auto have = items.find(json);
        const bool loaded = have != items.end() && have->second.loaded;
        if (!loaded && new_ones >= 6) return nullptr;
        const DrawnItem* item = drawn_item(items, s, json);
        if (item && !loaded) ++new_ones;
        return item;
    };
    const auto look = [&](int key) -> const DrawnItem* {
        const auto it = g_pack.looks.find(key);
        return it == g_pack.looks.end() ? nullptr : drawn(it->second);
    };
    // Every pocket keeps its place in the list, so its item isn't sent to the GPU again.
    const auto put = [&](const DrawnItem* item, const Mat4& model, float bright) {
        LooseItem loose;
        if (item) view_item(*item, model, loose.view);
        loose.light = light * bright;
        g_view.loose.push_back(loose);
    };
    const auto write = [&](const std::string& text, Vec3 at, float height) {
        height *= kLabelRoom;
        const auto [it, made] = labels.try_emplace(text);
        if (made) it->second = {draw_ammo(text, false), label_serial++};
        const AmmoPicture& picture = it->second.picture;
        if (picture.width <= 0 || picture.height <= 0) return;
        LooseLabel label;
        label.model = label_place(at, transform_direction(g_pack_frame, {0, 0, -1}),
                                  {height * static_cast<float>(picture.width) / static_cast<float>(picture.height), height, 1},
                                  g_view.eye);
        label.picture = &picture;
        label.serial = it->second.serial;
        g_view.loose_labels.push_back(label);
    };
    const auto name_of = [](const PackItem& item) {
        return item.wear >= 0 && item.wear < 99 ? item.name + "  " + std::to_string(item.wear) + "%" : item.name;
    };

    if (squares_layout != g_pack.layout || squares_active != g_pack.active || !squares_serial) {
        squares_layout = g_pack.layout, squares_active = g_pack.active;
        build_pockets(g_pack, squares);
        squares_serial = g_item_mesh_serial++;
    }
    {
        LooseItem pockets;
        pockets.view.shown = true;
        pockets.view.model = g_pack_frame;
        pockets.view.mesh = &squares;
        pockets.view.mesh_serial = squares_serial;
        pockets.view.rgba = leather.data();
        pockets.view.width = kPocketTexels * kPocketLooks, pockets.view.height = kPocketTexels;
        pockets.view.texture_serial = leather_serial;
        pockets.light = light;
        g_view.loose.push_back(pockets);
    }
    const DrawnItem* bag = drawn(g_pack.bag);
    put(bag, bag ? g_pack_frame * bag_under(bag->bounds, size) : Mat4{}, 1);
    const float room = 0.056f * size;
    // Something drawn once for each text it says, lying in the pack rather than turned to you.
    const auto lay = [&](const std::string& key, const auto& draw, const Mat4& middle, float high) {
        const auto [it, made] = labels.try_emplace(key);
        if (made) it->second = {draw(), label_serial++};
        const AmmoPicture& picture = it->second.picture;
        if (picture.width <= 0 || picture.height <= 0) return;
        LooseLabel label;
        label.model = middle * scale(Vec3{high * static_cast<float>(picture.width) / static_cast<float>(picture.height), high, 1});
        label.picture = &picture;
        label.serial = it->second.serial;
        g_view.loose_labels.push_back(label);
    };
    // The signs and the panel come before the numbers in the pockets, which come and go, to keep their places.
    for (size_t i = 0; i < g_pack.signs.size(); ++i) {
        const ShelfSign& sign = g_pack.signs[i];
        const SignLook how = g_pack.over_sign[0] == static_cast<int>(i) || g_pack.over_sign[1] == static_cast<int>(i) ? SignLook::Over
                             : sign.on ? SignLook::On : SignLook::Plain;
        lay("sign " + std::to_string(static_cast<int>(how)) + sign.text, [&] { return draw_sign(sign.text, how, sign.key); },
            g_pack_frame * translation(sign.at) * sign.turn, sign.high);
    }
    const std::vector<PanelLine> lines = g_pack.panel();
    const PanelSize panel = panel_size(lines);
    const float pixel = 0.00064f * size, panel_high = pixel * static_cast<float>(panel.rows);
    const Mat4 panel_middle = g_pack_frame * translation(g_pack.panel_at) * g_pack.panel_turn *
                              translation({0, g_pack.shelf.which == kBagPage ? 0.5f * panel_high : 0, 0});
    if (!lines.empty()) lay("panel " + panel_key(lines), [&] { return draw_panel(lines); }, panel_middle, panel_high);
    for (size_t i = 0; i < g_pack.pockets.size(); ++i) {
        const Pocket& pocket = g_pack.pockets[i];
        const PackItem there = g_pack.shown(pocket);
        const bool at = g_pack.over[0] == static_cast<int>(i) || g_pack.over[1] == static_cast<int>(i);
        const DrawnItem* item = there.key ? look(there.key) : nullptr;
        const Mat4 frame = g_pack_frame * translation(pocket.at) * pocket.turn;
        const ShelfThing* thing = pocket.place.section == kPackShelf ? g_pack.shelf.thing(pocket.place.slot) : nullptr;
        const bool picture = thing && g_pack.shelf.which == kMemoriesPage;
        const bool sought = thing || g_pack.search.empty() || g_pack.found(there.name);
        put(item, item ? frame * translation({0, 0, at ? 0.012f * size : 0}) *
                             (picture ? flat_in_pocket(item->bounds, room * (at ? 1.25f : 1.1f))
                                      : in_pocket(item->bounds, room * (at ? 1.25f : 1.0f)))
                       : Mat4{}, (at ? 1.5f : 1.0f) * (thing && !thing->can ? 0.3f : sought ? 1.0f : 0.12f));
        if (there.key && there.count > 1)
            write(std::to_string(there.count), transform_point(frame, Vec3{0.020f, -0.024f, 0.022f} * size), 0.017f * size);
        const bool carrying = g_pack.carry[0].count > 0 || g_pack.carry[1].count > 0;
        if (at && there.key && !carrying && !thing) write(name_of(there), transform_point(frame, Vec3{0, 0.055f, 0.03f} * size), 0.022f * size);
    }
    // What the parts on the panel look like, nearly flat so they don't stand out of it.
    for (size_t i = 0; i < lines.size(); ++i) {
        const DrawnItem* part = lines[i].item.empty() ? nullptr : drawn(lines[i].item);
        if (!part) continue;
        const Vec3 on = panel_icon(panel, static_cast<int>(i)) * pixel + Vec3{0, 0, 0.004f * size};
        put(part, panel_middle * translation(on) * scale({1, 1, 0.3f}) * in_pocket(part->bounds, 0.014f * size), 1);
    }
    for (int hand = 0; hand < 2; ++hand) {
        const Backpack::Carry& c = g_pack.carry[hand];
        const DrawnItem* item = c.count > 0 && g_view.hands[hand].valid ? look(c.item.key) : nullptr;
        put(item, item ? g_view.hands[hand].pose * g_pack_turn[hand] * in_pocket(item->bounds, 0.075f * size) : Mat4{}, 1.2f);
        if (c.count <= 0 || !g_view.hands[hand].valid) continue;
        const std::string many = c.count > 1 ? std::to_string(c.count) + " " : "";
        write(many + name_of(c.item), pack_tip(hand) + Vec3{0, 0.065f * size, 0}, 0.022f * size);
    }
}

// What lies on the bench, and what floats over it. Call once the frame's camera is known.
void show_anvil(const Settings& s) {
    struct Written {
        AmmoPicture picture;
        uint64_t serial;
    };
    static std::map<std::string, Written> labels;
    static uint64_t label_serial = 1;
    if (labels.size() > 300) labels.clear();
    g_view.loose.clear();
    g_view.loose_labels.clear();
    if (g_anvil.stage == Anvil::Stage::Idle) g_anvil_items.clear();
    Mat4 frame;
    int side = 1;
    if (!s.hand_craft || !g_plugin_connected || !g_context.game_relative || g_context.menu_open || !g_hmd_valid ||
        !anvil_in_room(s, frame, side))
        return;
    const auto show = [&](const std::string& json, const auto& place, float light) {
        const DrawnItem* item = json.empty() ? nullptr : drawn_item(g_anvil_items, s, json);
        if (!item) return;
        LooseItem loose;
        view_item(*item, frame * place(item->bounds), loose.view);
        loose.light = light;
        g_view.loose.push_back(loose);
    };
    const auto write = [&](const std::string& text, bool bad, Vec3 at, float height = 0.035f) {
        if (text.empty()) return;
        height *= kLabelRoom;
        const auto [it, made] = labels.try_emplace(text + (bad ? "!" : ""));
        if (made) it->second = {draw_ammo(text, bad), label_serial++};
        const AmmoPicture& picture = it->second.picture;
        const float width = height * static_cast<float>(picture.width) / static_cast<float>(std::max(picture.height, 1));
        LooseLabel label;
        label.model = label_place(transform_point(frame, at), transform_direction(frame, {0, 0, -1}), {width, height, 1},
                                  g_view.eye);
        label.picture = &picture;
        label.serial = it->second.serial;
        g_view.loose_labels.push_back(label);
    };
    const float shift = g_anvil_place.room.shift, middle = shift * static_cast<float>(side);
    // What to do next stands at the bench's front edge, or over it before you begin.
    if (g_anvil.stage == Anvil::Stage::Idle) {
        if (length(transform_point(inverse(frame), position_of(g_hmd))) < 3) write(g_anvil.hint(), false, {middle, 0.45f, 0.1f}, 0.05f);
        return;
    }
    write(g_anvil.hint(), false, {middle, 0.12f, 0.4f}, 0.036f);
    for (const Anvil::SignPost& sign : g_anvil.signs()) {
        const bool at = g_anvil.near_sign == sign.what;
        const auto [it, made] = labels.try_emplace((at ? "sign+" : "sign ") + sign.key + "\t" + sign.text);
        if (made) it->second = {draw_sign(sign.text, at ? SignLook::Over : SignLook::Plain, sign.key), label_serial++};
        const AmmoPicture& picture = it->second.picture;
        const float high = at ? 0.088f : 0.078f;
        LooseLabel label;
        label.model = label_place(transform_point(frame, sign.at), transform_direction(frame, {0, 0, -1}),
                                  {high * static_cast<float>(picture.width) / static_cast<float>(std::max(picture.height, 1)), high, 1}, g_view.eye);
        label.picture = &picture;
        label.serial = it->second.serial;
        g_view.loose_labels.push_back(label);
    }
    // The bench on the left, what the thing you're making takes on the right.
    const auto panel = [&](const std::vector<PanelLine>& lines, bool right) {
        if (lines.empty()) return;
        const auto [it, made] = labels.try_emplace("panel " + panel_key(lines));
        if (made) it->second = {draw_panel(lines), label_serial++};
        const PanelSize size = panel_size(lines);
        const float pixel = 0.0022f;  // blocks a unit of Hytale's interface
        const float meters = 1 / std::max(s.world_scale, 0.1f);
        LooseLabel label;
        const Vec3 at = transform_point(frame, Anvil::panel_at(right, side, shift));
        const Mat4 turned = label_place(at, transform_direction(frame, {0, 0, -1}), {1, 1, 1}, g_view.eye);
        label.model = turned * scale(Vec3{static_cast<float>(size.columns), static_cast<float>(size.rows), 0} * (pixel * meters) + Vec3{0, 0, 1});
        label.picture = &it->second.picture;
        label.serial = it->second.serial;
        g_view.loose_labels.push_back(label);
        for (size_t i = 0; i < lines.size(); ++i) {
            const DrawnItem* item = lines[i].item.empty() ? nullptr : drawn_item(g_anvil_items, s, lines[i].item);
            if (!item) continue;
            const Vec3 on = panel_icon(size, static_cast<int>(i)) * (pixel * meters) + Vec3{0, 0, 0.012f * meters};
            LooseItem loose;
            view_item(*item, turned * translation(on) * scale({meters, meters, 0.3f * meters}) * stand_at(item->bounds, {}, 0.045f), loose.view);
            loose.light = std::fmax(1.0f, 0.55f / std::fmax(g_light, 0.05f));
            g_view.loose.push_back(loose);
        }
    };
    panel(bench_lines(g_anvil.bench, g_anvil.stage == Anvil::Stage::Loading ? g_anvil.done_percent : -1), false);
    panel(parts_lines(g_anvil), true);
    using Bounds = blocky::Bounds;
    const float unit = item_unit(s) * std::max(s.world_scale, 0.1f);
    const float done = g_anvil.stage == Anvil::Stage::Done ? g_anvil.done_for : -1;
    // It takes the shape of a blade as you go, and glows for a moment at each blow.
    if (done < 0 && g_anvil.bar_down()) {
        // Dark when it's one you have too little of to make anything.
        const bool none = g_anvil.stage == Anvil::Stage::Choosing &&
                          std::none_of(g_anvil.choices.begin(), g_anvil.choices.end(), [](const AnvilChoice& c) { return c.can; });
        const float flash = std::clamp(1 - g_anvil.since_blow / 0.35f, 0.0f, 1.0f);
        show(g_anvil.bar, [&](const Bounds& b) { return lie_on_anvil(b, unit, g_anvil.progress()); },
             (1.0f + 0.4f * g_anvil.progress() + 0.8f * flash) * (none ? 0.3f : 1.0f));
    }
    if (g_anvil.upgrading && done < 0)
        write(std::to_string(g_anvil.blows) + "/" + std::to_string(g_anvil.needed), false, Anvil::picked_at(side));
    const int count = static_cast<int>(g_anvil.choices.size());
    const auto name_under = [&](const std::string& text, bool bad, Vec3 at, float below, bool close) {
        const std::vector<std::string> name = wrap_name(text, 10);
        for (size_t row = 0; row < name.size(); ++row)
            write(name[row], bad, at + Vec3{0, -below - 0.03f * static_cast<float>(row), 0.04f}, close ? 0.034f : 0.028f);
    };
    if (g_anvil.offering()) {
        const float size = g_anvil.stage == Anvil::Stage::Metals ? 0.18f : 0.3f;
        for (const auto& [which, at] : g_anvil.places()) {
            const AnvilChoice& choice = g_anvil.choices[static_cast<size_t>(which)];
            const bool close = g_anvil.near_choice == which;
            const bool plain = choice.can || g_anvil.stage == Anvil::Stage::Metals;
            show(choice.item, [&, at = at](const Bounds& b) { return stand_at(b, at, size, close ? 1.2f : 1.0f); },
                 (choice.can ? 1.0f : 0.3f) * (close ? 1.35f : 1.0f));
            name_under(choice.name, !plain, at, 0.18f, close);
        }
    } else if (g_anvil.stage == Anvil::Stage::Loading) {
        const Mat4 back = inverse(frame);
        const auto carried = [&](int key) {
            return (g_anvil.carrying[0] && g_anvil.carried[0].key == key) || (g_anvil.carrying[1] && g_anvil.carried[1].key == key);
        };
        for (const auto& [which, at] : g_anvil.places()) {
            const BenchGood& good = g_anvil.goods[static_cast<size_t>(which)];
            if (carried(good.key)) continue;
            const bool close = g_anvil.near_choice == which;
            show(good.item, [&, at = at](const Bounds& b) { return stand_at(b, at, 0.16f, close ? 1.2f : 1.0f); },
                 (good.too_good ? 0.3f : good.where() == BenchGood::Out ? 1.4f : 1.0f) * (close ? 1.35f : 1.0f));
            name_under(good.name + " (" + std::to_string(good.count) + ")", good.too_good, at, 0.12f, close);
        }
        for (int hand = 0; hand < 2; ++hand) {
            if (!g_anvil.carrying[hand] || !g_view.hands[hand].valid) continue;
            const Vec3 at = transform_point(back, position_of(g_view.hands[hand].pose));
            show(g_anvil.carried[hand].item, [&](const Bounds& b) { return stand_at(b, at, 0.16f); }, 1.3f);
        }
    } else if (g_anvil.picked >= 0 && g_anvil.picked < count) {
        const std::string& made = g_anvil.choices[static_cast<size_t>(g_anvil.picked)].item;
        if (done < 0) {
            const Vec3 at = Anvil::picked_at(side) + Vec3{shift == 0 ? 0.25f * static_cast<float>(side) : 0, 0, 0};
            show(made, [&](const Bounds& b) { return stand_at(b, at, 0.3f); }, 0.8f);
            write(std::to_string(g_anvil.blows) + "/" + std::to_string(g_anvil.needed), false, at + Vec3{0, -0.2f, 0.02f});
        } else {
            // Finished, it rises off the anvil and is gone into your bag.
            const float t = std::clamp(done / Anvil::kDoneFor, 0.0f, 1.0f);
            const float size = std::max(0.55f * std::fmin(1.0f, (1 - t) * 5), 0.001f);
            show(made, [&](const Bounds& b) { return stand_at(b, {0, 0.3f + 0.35f * t, 0.1f}, size); }, 1.8f - 0.8f * t);
        }
    }
}

// An open glider overhead, a bar in each hand. False when there's none to
// draw, and Hytale's own drawing shows it.
bool draw_glider(const Settings& s) {
    if (!s.real_items || !g_gliding || !g_hmd_valid || !g_view.hands[0].valid || !g_view.hands[1].valid) return false;
    for (int slot = 0; slot < 2; ++slot) {
        const auto loaded = items::held(slot, fist_unit(s));
        if (!loaded || !loaded->item.glider) continue;
        Vec3 bars[2], ahead;
        if (!held::glider_bars(loaded->item, bars[0], bars[1], &ahead)) continue;
        Mat4 palms[2];
        Vec3 points[2];
        for (int hand = 0; hand < 2; ++hand) {
            palms[hand] = g_view.hands[hand].pose * translation(kPalm);
            points[hand] = transform_point(palms[hand], hold_point(s, hand));
        }
        if (length(points[1] - points[0]) < 0.05f) return false;
        const float unit = item_unit(s);
        // Tipped as you tip it.
        const float nose = s.glider_lean ? std::clamp(g_glide.nose, -0.6f, 0.6f) : 0.0f;
        const Vec3 up = Vec3{0, 1, 0} * std::cos(nose) - g_glide.ahead * std::sin(nose);
        const Mat4 placed = held::glider_pose(points[0], points[1], up, bars[0], bars[1], unit);
        ItemInHand& in = g_items[0];
        if (in.loaded != loaded) in.state = {}, in.string = {}, in.loaded = loaded;
        g_items[1].loaded = nullptr;
        in.main = false;
        step_item(s, in, 0, g_frame_dt);
        show_item(s, 0, placed * scale(Vec3{1, 1, 1} * (1 / unit)));
        // Each hand goes to its bar, arm and all.
        for (int hand = 0; hand < 2; ++hand) {
            const Mat4 around = held::fist_on_bar(transform_point(placed, bars[hand]), transform_direction(placed, ahead),
                                                  transform_direction(palms[hand], {0, 0, -1}));
            close_fist(s, hand, around * inverse_rigid(upright_hold(s, hand)), around, 1);
        }
        return true;
    }
    return false;
}

// After the poses for the next frame arrive: where each eye goes in Hytale.
void prepare_world(const Settings& s, bool showed_world) {
    for (int hand = 0; hand < 2; ++hand) g_view.hands[hand].placed = g_view.items[hand].shown = false;
    // 3D only once you're playing in a world: Hytale's main menu draws a 3D
    // scene too, from a fixed camera, and that belongs on the big screen.
    const bool was_latched = g_world_latched;
    if ((g_context.game_relative && !g_context.menu_open) || g_force_world.exchange(false)) g_world_latched = true;
    g_non_world_frames = showed_world || !stereo::wanted() ? 0 : g_non_world_frames + 1;
    // A loading screen with the cursor back: the world is gone. While mouse look
    // stays on (waiting for chunks) the world is still coming, so stay put.
    if (g_non_world_frames > 45 && !g_context.game_relative) g_world_latched = false;
    {
        // Leaving a world for the main menu moves the camera far away at once.
        Mat4 v;
        Vec3 f, position;
        if (stereo::wanted() && stereo::engine_camera(v, f, position)) {
            if (g_have_jump_check && !g_context.game_relative && length(position - g_jump_check) > 40.0f)
                g_world_latched = false;
            g_jump_check = position;
            g_have_jump_check = true;
        } else {
            g_have_jump_check = false;
        }
    }
    if (was_latched != g_world_latched)
        logf(g_world_latched ? "Playing in a world: 3D on" : "No world showing for a while: back to the big screen");
    if (!s.world_view || !g_hmd_valid || !g_world_latched) {
        stereo::disable();
        g_world_aligned = false;
        g_room_steps = {};
        g_walker.reset();
        g_room_locked = false;
        g_crouch = {};
        return;
    }
    const Vec3 forward = transform_direction(g_hmd, {0, 0, -1});
    Mat4 engine_view;
    Vec3 engine_forward, engine_position;
    const bool have_engine = stereo::engine_camera(engine_view, engine_forward, engine_position);
    if (!g_world_aligned || g_recenter.exchange(false)) {
        g_neutral = position_of(g_hmd);
        g_body_offset = {};
        g_room_locked = false;
        g_walker.reset();
        g_yaw_offset = have_engine ? MouseFollower::wrap(yaw_of(engine_forward) - yaw_of(forward)) : 0.0f;
        g_world_aligned = true;
        g_hud_placed = false;
        g_follower.lose_track();
    }

    // Steer Hytale's camera after the head, so aiming, movement and what it
    // loads all follow where you look.
    if (have_engine && g_context.game_relative && !g_context.menu_open && s.controller_input) {
        // Or after the right controller, with Aim with your hand. Not while the
        // server plugin lands swings at the hand: Hytale only draws what its
        // camera faces, so pointing behind you would blank out your view.
        const HandView& aim_hand = g_view.hands[s.left_handed ? 0 : 1];
        const bool by_hand = s.aim_with_hand && aim_hand.valid && !g_plugin_connected;
        Vec3 aim = by_hand ? transform_direction(aim_hand.pose, {0, 0, -1}) : forward;
        // How far the camera can turn toward something with all you see still drawn.
        const auto lean = [&](const Vec3& target, float limit) {
            Mat4 eye_projection[2], eye_view[2];
            for (int e = 0; e < 2; ++e) {
                const ::vr::EVREye eye = e == 0 ? ::vr::Eye_Left : ::vr::Eye_Right;
                eye_projection[e] = eye_projection_near(e);
                eye_view[e] = inverse_rigid(g_hmd * from_rows34(::vr::VRSystem()->GetEyeToHeadTransform(eye).m));
            }
            return turn_within_view(forward, target, limit, stereo::engine_projection(), eye_projection, eye_view);
        };
        Vec3 ray_origin, ray_direction;
        if (g_act.aiming) {
            const Vec3 leaning = lean(g_act.direction, 0.6f);
            const float off = std::acos(std::clamp(dot(leaning, normalize(g_act.direction)), -1.0f, 1.0f));
            const bool enough = off <= std::fmax(g_act.slack, 0.002f);
            aim = g_act.exact && !enough ? g_act.direction : leaning;
            const Vec3 needed = enough ? leaning : g_act.direction;
            const float close = shoots() ? 0.012f : 0.02f;
            const bool there =
                std::fabs(MouseFollower::wrap(yaw_of(needed) + g_yaw_offset - yaw_of(engine_forward))) < close &&
                std::fabs(pitch_of(needed) - pitch_of(engine_forward)) < close;
            // A click goes out behind the motion already sent, so it needn't
            // wait to see the camera there. A shot does, to be sure.
            g_act.ready = there || (!shoots() && g_follower.arrived && dot(g_act.sent, normalize(needed)) > 0.9998f);
            g_act.sent = normalize(aim);
        } else if (!by_hand && s.aim_actions_by_hand && g_aim_look_valid && g_held_kind != "bow" &&
                   action_ray(s, false, ray_origin, ray_direction) && aim_answer_fits(ray_direction)) {
            // Between clicks the camera leans toward what your hand points at,
            // so Hytale's outline sits on the block under your line. Only a
            // little way off your gaze: about 15 degrees.
            aim = lean(aim_look_now(ray_direction), 0.26f);
        }
        if (g_signature_for > 0 && !g_act.aiming) aim = lunge_way(aim, forward, 0.17f);
        const float target_yaw = MouseFollower::wrap(yaw_of(aim) + g_yaw_offset);
        int dx = 0, dy = 0;
        if (jump_settling()) {
            // The jump sets the camera to where it looked a moment ago; that
            // isn't the mouse's doing, so don't learn from it.
            g_follower.lose_track();
        }
        g_follower.pull = g_act.aiming && g_act.exact ? 1.0f : 0.6f;  // all at once while a click waits on it
        g_follower.step(yaw_of(engine_forward), pitch_of(engine_forward), target_yaw, pitch_of(aim), dx, dy);
        static int logged_lag = 0;
        if (g_follower.known && g_follower.lag != logged_lag) {
            logged_lag = g_follower.lag;
            logf("Camera: Hytale's answers the mouse %d frames later, %.5f and %.5f degrees a count", logged_lag,
                 g_follower.gain_yaw * 57.29578f, g_follower.gain_pitch * 57.29578f);
        }
        sdl::inject_mouse_motion(dx, dy);
    } else {
        g_follower.lose_track();
    }

    // For the comfort vignette: how fast Hytale moves you when the stick doesn't.
    if (have_engine && showed_world && !jump_settling()) {
        static Vec3 last_position;
        static uint64_t last_tick = 0;
        const uint64_t tick = GetTickCount64();
        const Vec3 moved = engine_position - last_position;
        const bool steps = g_walker.walking;
        g_carried = last_tick && tick - last_tick < 300
                        ? g_carried_motion.step(moved.x, moved.y, moved.z, g_frame_dt, g_stick_moving || steps)
                        : 0.0f;
        last_position = engine_position;
        last_tick = tick;
    } else {
        g_carried = 0;
    }

    // Room-scale: the view stays fixed in the world while you stand or walk
    // in your room, and the character steps after your head. The stick, a push,
    // falling and the like carry the view along with the character. So does what
    // you ride.
    const bool walk = s.room_walk && !s.seated && s.controller_input && have_engine && showed_world && g_context.game_relative &&
                      !g_context.menu_open && !carried_by_hands() && !g_mounted;
    // From the spot the view hangs from to your head, in the world.
    const auto head_off = [&](float yaw) {
        Vec3 off = transform_direction(rotation_y(yaw), position_of(g_hmd) - g_neutral) * s.world_scale;
        off.y = 0;
        return off;
    };
    if (walk) {
        // You turn on the spot, wherever in your room that is by now.
        const Vec3 swung = turned_away((position_of(g_hmd) - g_neutral) * s.world_scale, g_turned_yaw, g_yaw_offset);
        g_body_offset = g_body_offset - swung;
        g_room_anchor = g_room_anchor - swung;
        const Vec3 from = g_room_locked ? g_room_anchor : engine_position + g_body_offset;
        g_room_steps = g_walker.step(from + head_off(g_yaw_offset), engine_position, yaw_of(engine_forward), g_frame_dt,
                                     g_crouch_key || g_hytale_crouched, s.key_walk > 0 && s.walk_softly, g_stick_moving);
    } else {
        g_room_steps = {};
        g_walker.reset();
    }
    if (g_mounted && have_engine) {
        // In a boat or on a mount the view hangs from the seat. You can lean, not walk out of it.
        const Mat4 turn = rotation_y(g_yaw_offset);
        const Vec3 head = position_of(g_hmd);
        const Vec3 off = transform_direction(turn, head - g_neutral) * s.world_scale + g_body_offset;
        const Vec3 kept = g_take_seat ? Vec3{} : lean_from_seat({off.x, 0, off.z});
        const Vec3 room = transform_direction(rotation_y(-g_yaw_offset), kept) * (1.0f / std::max(s.world_scale, 0.1f));
        g_neutral.x = head.x - room.x;
        g_neutral.z = head.z - room.z;
        g_body_offset = {};
        g_take_seat = false;
    }
    g_turned_yaw = g_yaw_offset;
    // A jump carries it too, however many frames Hytale takes over it.
    const bool lock = walk && !g_room_steps.pushed && !jump_settling();
    if (lock && !g_room_locked) {
        // Right where the view is now, the steady view's share included.
        Vec3 steady = stereo::view_offset() - g_shown_offset;
        steady.y = 0;
        if (length(steady) > 0.15f) steady = {};
        g_room_anchor = engine_position + g_body_offset + steady;
    }
    // Let go, the view goes along from where it was a frame ago: what the character
    // has moved since is what carries it.
    g_room_locked = lock;
    if (lock) {
        g_body_offset = g_room_anchor - engine_position;
        g_body_offset.y = 0;
    }
    if (walk) {
        // On the way with the stick, the character comes back under your head.
        static Vec3 last_position;
        const Vec3 went = engine_position - last_position;
        last_position = engine_position;
        const Vec3 apart = head_off(g_yaw_offset) + g_body_offset;
        if (g_stick_moving && std::hypot(went.x, went.z) > 2.0f * g_frame_dt)
            g_body_offset = g_body_offset + drift_together(apart, g_frame_dt) - apart;
        if (g_walker.walking) {
            static float seconds = 0, sum = 0, most = 0;
            seconds += g_frame_dt, sum += length(apart) * g_frame_dt, most = std::fmax(most, length(apart));
            if (seconds > 5) {
                logf("Room: 5 s of steps, your character %.2f blocks from under your head on average, %.2f at most",
                     sum / seconds, most);
                seconds = sum = most = 0;
            }
        }
        // Pushed or stuck far from where you stand: catch the view up.
        if (length(apart) > 2.0f) {
            g_room_anchor = engine_position;
            g_body_offset = {};
            g_neutral.x = position_of(g_hmd).x;
            g_neutral.z = position_of(g_hmd).z;
            g_walker.reset();
        }
    } else {
        // Walking in your room left your head off the spot 3D started at, and the
        // character off the other way. Make that one offset from the character to
        // your head, which moves nothing in view. Easing only the character's part
        // away would slide you as far as you had walked, into the wall you climb.
        const Mat4 turn = rotation_y(g_yaw_offset);
        const Vec3 head = position_of(g_hmd);
        Vec3 off = transform_direction(turn, head - g_neutral) * s.world_scale + g_body_offset;
        // Then your character comes under your head. Holding on, the view stays
        // on your hand meanwhile; otherwise it's the view that moves.
        if (carried_by_hands()) off = settle_over_character(off, g_climb.holder >= 0 ? 0.0f : kLeanReach, g_frame_dt);
        const Vec3 room = transform_direction(rotation_y(-g_yaw_offset), off) * (1.0f / std::max(s.world_scale, 0.1f));
        g_neutral.x = head.x - room.x;
        g_neutral.z = head.z - room.z;
        g_body_offset = {};
    }

    // Height follows your head 1:1 from where it was when 3D started or you
    // last recentered, kept within half a meter up (a meter down, for
    // crouching) so it can't leave the body.
    const float head_y = position_of(g_hmd).y;
    {
        const float up = 0.5f, down = s.real_crouch && !s.seated ? 1.0f : 0.5f;
        if (head_y - g_neutral.y > up) g_neutral.y = head_y - up;
        if (head_y - g_neutral.y < -down) g_neutral.y = head_y + down;
    }
    {
        const float drop = g_neutral.y - head_y;  // meters below standing
        const bool can = s.real_crouch && !s.seated && have_engine && g_context.game_relative && !g_context.menu_open &&
                         !g_stand_to_eat && !in_boat();
        const float engine_y = engine_position.y;
        if (!g_crouch.down && can && drop > s.crouch_depth) {
            g_crouch.down = true;
            g_crouch.t = 0;
            g_crouch.ref_y = engine_y;
            g_crouch.peak = 0;
        } else if (g_crouch.down && (!can || drop < s.crouch_depth * 0.6f)) {
            g_crouch.down = false;
            g_crouch.t = 0;
            g_crouch.release_y = engine_y;
        }
        g_crouch.t += g_frame_dt;
        if (g_crouch.down) {
            // While Hytale lowers its camera, lift by exactly that; then hold it.
            if (g_crouch.t < 0.5f) g_crouch.peak = std::fmax(g_crouch.peak, std::fmin(0.8f, g_crouch.ref_y - engine_y));
            g_crouch.lift = g_crouch.t < 0.5f ? std::fmax(0.0f, std::fmin(0.8f, g_crouch.ref_y - engine_y)) : g_crouch.peak;
        } else if (g_crouch.peak > 0) {
            // Standing: give it back as Hytale raises its camera.
            const float rise = engine_y - g_crouch.release_y;
            g_crouch.lift = std::fmax(0.0f, std::fmin(g_crouch.lift, g_crouch.peak - rise));
            if (g_crouch.t > 0.5f) g_crouch.lift *= 1.0f - std::fmin(1.0f, 8.0f * g_frame_dt);
            if (g_crouch.lift < 0.003f) g_crouch.peak = g_crouch.lift = 0;
        }
    }

    stereo::EyeSetup setup;
    for (int e = 0; e < 2; ++e) {
        setup.headset_projection[e] = eye_projection_near(e);
        setup.eye_to_head[e] =
            from_rows34(::vr::VRSystem()->GetEyeToHeadTransform(e == 0 ? ::vr::Eye_Left : ::vr::Eye_Right).m);
    }
    setup.head = rotation_y(g_yaw_offset) * translation(Vec3{} - g_neutral) * g_hmd;
    setup.world_scale = s.world_scale;
    setup.anchor = g_room_locked ? g_room_anchor : g_body_offset;
    setup.world_locked = g_room_locked;
    g_shown_offset = g_body_offset;
    setup.no_occlusion = s.no_occlusion;
    setup.batch_draws = s.batch_draws;
    static int smooth_logged = -1;
    if (smooth_logged != s.smooth_shading) {
        smooth_logged = s.smooth_shading;
        logf("Smoother shading %s", s.smooth_shading ? "on" : "off");  // to compare the timings around it
    }
    setup.draw_at_gaze = s.draw_at_gaze;
    setup.smooth_shading = s.smooth_shading;
    setup.crisp_shadows = s.crisp_shadows;
    setup.corner_shading = s.corner_shading;
    setup.steady = s.steady_view && !jump_settling();  // or it would trail behind a jump
    setup.lift = g_crouch.lift;
    setup.holding = g_climb.holder >= 0 && g_climb.holder == g_held_with && !g_climb.over &&
                    g_view.hands[g_climb.holder].valid;
    if (setup.holding) {
        setup.held_at = g_held_at;
        setup.hold_hand = palm_offset(s, g_climb.holder);
    }
    // An open glider is held above your head by both arms, as Hytale draws
    // it in first person, not in one controller's hand.
    setup.show_arms = (s.show_arms || g_gliding) && g_scope < 0.5f && !draw_glider(s);
    // Hytale's hand and item go on the attack hand: from the controller's tip
    // back to the palm, tipped forward by item_tilt.
    const int grip_hand = item_hand(s);
    // A spyglass at your eye isn't drawn over the view through it.
    setup.hytale_hand = s.hytale_hand && !g_gliding && g_scope < 0.5f;
    setup.item_size = s.item_size;
    setup.item_hand = grip_hand;
    setup.held = g_held_kind == "bow"     ? stereo::EyeSetup::Held::Bow
                 : g_held_kind == "food"  ? stereo::EyeSetup::Held::Food
                 : g_held_kind == "block" ? stereo::EyeSetup::Held::Block
                 : g_held_kind == "crossbow" ? stereo::EyeSetup::Held::Crossbow
                 : g_held_kind == "shield" ? stereo::EyeSetup::Held::Shield
                 : aimed_kind()           ? stereo::EyeSetup::Held::Aimed
                                          : stereo::EyeSetup::Held::Other;
    setup.offhand_shield = g_shield_ready;
    const float degrees = 3.14159265f / 180.0f;
    for (int hand = 0; hand < 2; ++hand) {
        setup.grip_valid[hand] = g_view.hands[hand].valid && g_hmd_valid;
        if (!setup.grip_valid[hand]) continue;
        // The off hand mirrors the item hand's turn and tilt.
        setup.palm[hand] = inverse_rigid(g_hmd) * g_view.hands[hand].pose * translation(kPalm);
        setup.grip[hand] = setup.palm[hand] * rotation_x(-s.item_tilt * degrees) * rotation_y(s.item_turn * degrees);
    }
    // With your character's arms, the item goes where its hand holds it.
    const avatar::Model* character = s.character_arms ? avatar::ready() : nullptr;
    setup.arm_unit = g_view.arm_scale;
    if (character) {
        const avatar::Arm& arm = character->arms[grip_hand];
        setup.hand_valid = arm.has_hand && !arm.vertices.empty();
        setup.attachment_valid = arm.has_attachment && !arm.vertices.empty();
        std::memcpy(setup.hand.m, arm.hand, sizeof(arm.hand));
        std::memcpy(setup.attachment.m, arm.attachment, sizeof(arm.attachment));
        // The item goes through your closed fingers, where your character holds
        // things (its item point), upright out of the fist and leaning a little
        // forward, its head or blade facing ahead.
        for (int hand = 0; hand < 2; ++hand) {
            if (!setup.grip_valid[hand]) continue;
            const avatar::Arm& held = character->arms[hand];
            const Vec3 point = held.has_attachment ? Vec3{held.attachment[12], held.attachment[13], held.attachment[14]} *
                                                         g_view.arm_scale
                                                   : Vec3{};
            setup.grip[hand] = setup.palm[hand] * translation(point) *
                               rotation_x((-120.0f - s.grip_tilt) * degrees) * rotation_z((90.0f + s.grip_turn) * degrees);
            // A shield in your other hand stays upright whatever this one holds.
            if (hand != grip_hand && g_shield_ready) continue;
            // A bow is held by its middle, not its end.
            if (g_held_kind == "bow") setup.grip[hand] = setup.grip[hand] * translation({0, 0, s.bow_grip * s.item_size});  // the middle comes from the bow's shape
            // Pointed ahead along your hand, held by its grip like a pistol: barrel
            // where the controller points, its grip or stock side down.
            if (aimed_kind()) {
                // A crossbow's limbs go out to the sides instead.
                Mat4 point_ahead = rotation_x(3.14159265f);
                if (g_held_kind != "crossbow") {
                    point_ahead.at(0, 0) = 0, point_ahead.at(1, 0) = -1, point_ahead.at(2, 0) = 0;
                    point_ahead.at(0, 1) = -1, point_ahead.at(1, 1) = 0, point_ahead.at(2, 1) = 0;
                    point_ahead.at(0, 2) = 0, point_ahead.at(1, 2) = 0, point_ahead.at(2, 2) = -1;
                }
                setup.grip[hand] = setup.palm[hand] * translation(point) * rotation_x(-s.grip_tilt * degrees) *
                                   rotation_y(s.grip_turn * degrees) * point_ahead;
            }
            // Round food sits on top of your hand, not through your fingers;
            // slender food (meat on a bone) goes through your fist by its end.
            if (g_held_kind == "food" && !stereo::held_item_slender())
                setup.grip[hand] = setup.palm[hand] * translation(point + Vec3{0, 0.06f * s.item_size, 0}) *
                                   rotation_x(-s.grip_tilt * degrees) * rotation_y(s.grip_turn * degrees);
        }
    }
    stereo::set_item_fixes(s.item_fixes);
    if (!g_gliding) take_items(s, setup, grip_hand);
    find_places(s, setup, grip_hand);
    mark_spot(s, setup, grip_hand);
    two_hand_grip(s, setup, grip_hand);
    // A hand lights up a little at a block it can take hold of.
    for (int hand = 0; hand < 2; ++hand) {
        if (g_climb.holder == hand) g_view.hands[hand].glow = 1;
        else if (g_hands_on.holding[hand]) g_view.hands[hand].glow = 1;
        else if (g_hands_on.touching(hand)) g_view.hands[hand].glow = std::fmax(g_view.hands[hand].glow, 0.5f);
        else if (g_rowing.reach(hand) >= 0) g_view.hands[hand].glow = std::fmax(g_view.hands[hand].glow, 0.5f);
        else if (g_climb.touch & (1 << hand)) g_view.hands[hand].glow = std::fmax(g_view.hands[hand].glow, 0.3f);
    }
    if (!g_gliding) draw_items(s, setup, grip_hand);
    hold_at_anvil(s, setup, grip_hand);
    hold_oars(s, setup);
    empty_hands_for_pack(setup);
    find_food(s, setup, grip_hand);
    // Where the item is drawn in each hand, for swings to follow its blade.
    for (int hand = 0; hand < 2; ++hand) {
        g_grip_pose_valid[hand] = s.hytale_hand && setup.grip_valid[hand] && g_hmd_valid;
        if (g_grip_pose_valid[hand]) g_grip_pose[hand] = g_hmd * setup.grip[hand];
    }
    note_barrel(setup, grip_hand);
    step_trails(s, grip_hand);
    stereo::set_eyes(setup);
}

// Where the frame's time goes, for the log line every 5 seconds: waiting for
// SteamVR's next frame (spare time, or a GPU that's behind), our own work at
// the end of the frame, and the GPU as SteamVR measured it.
struct Timing {
    int frames = 0, gpu_frames = 0;
    double wait_ms = 0, end_ms = 0, gpu_ms = 0, interval_ms = 0;
    int dropped = 0;
    // Stutters: frames that took much longer than the ones before them, and
    // where the longest one's time went.
    int stutters = 0, pace[4] = {};  // pace: frames shown for 1, 2, 3 or more of the headset's
    double worst_ms = 0, worst_wait_ms = 0, worst_end_ms = 0, worst_ready_ms = 0;
    stereo::FrameCost worst;
} g_timing;
double g_usual_ms = 0;  // how long frames have been taking lately
LARGE_INTEGER g_frame_done{};
double g_ready_ms = 0;  // reading the controllers and placing the eyes, after g_frame_done

double ms_between(const LARGE_INTEGER& from, const LARGE_INTEGER& to) {
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    return 1000.0 * static_cast<double>(to.QuadPart - from.QuadPart) / static_cast<double>(frequency.QuadPart);
}

double ticks_ms(long long ticks) {
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    return 1000.0 * static_cast<double>(ticks) / static_cast<double>(frequency.QuadPart);
}

void note_stutter(double ms, double wait_ms, double end_ms, const stereo::FrameCost& cost) {
    static const float hz = [] {
        const float value = ::vr::VRSystem()->GetFloatTrackedDeviceProperty(::vr::k_unTrackedDeviceIndex_Hmd,
                                                                            ::vr::Prop_DisplayFrequency_Float);
        return value > 1.0f ? value : 72.0f;
    }();
    const int shown = static_cast<int>(std::lround(ms * hz / 1000.0));
    ++g_timing.pace[shown <= 1 ? 0 : (shown >= 4 ? 3 : shown - 1)];
    if (g_usual_ms > 0 && ms > g_usual_ms * 1.4 && ms > g_usual_ms + 8.0) ++g_timing.stutters;
    g_usual_ms = g_usual_ms > 0 ? g_usual_ms + (std::fmin(ms, g_usual_ms * 2.0) - g_usual_ms) * 0.05 : ms;
    if (ms <= g_timing.worst_ms) return;
    g_timing.worst_ms = ms;
    g_timing.worst_wait_ms = wait_ms;
    g_timing.worst_end_ms = end_ms;
    g_timing.worst_ready_ms = g_ready_ms;
    g_timing.worst = cost;
}

void note_frame_timing(const LARGE_INTEGER& begin, const LARGE_INTEGER& wait, const LARGE_INTEGER& done) {
    const stereo::FrameCost cost = stereo::take_frame_cost();
    if (g_frame_done.QuadPart && stereo::wanted())
        note_stutter(ms_between(g_frame_done, done), ms_between(wait, done), ms_between(begin, wait), cost);
    g_frame_done = done;
    ++g_timing.frames;
    g_timing.end_ms += ms_between(begin, wait);
    g_timing.wait_ms += ms_between(wait, done);
    ::vr::Compositor_FrameTiming timing{};
    timing.m_nSize = sizeof(timing);
    if (!::vr::VRCompositor()->GetFrameTiming(&timing, 1)) return;
    ++g_timing.gpu_frames;
    g_timing.gpu_ms += timing.m_flPreSubmitGpuMs;
    g_timing.interval_ms += timing.m_flClientFrameIntervalMs;
    g_timing.dropped += static_cast<int>(timing.m_nNumDroppedFrames);
}

std::string take_timing() {
    const double n = g_timing.frames > 0 ? g_timing.frames : 1, g = g_timing.gpu_frames > 0 ? g_timing.gpu_frames : 1;
    char text[256];
    std::snprintf(text, sizeof(text),
                  "SteamVR says %.1f ms a frame, %.1f ms of it on the GPU, %d dropped; %.1f ms waiting for SteamVR, "
                  "%.1f ms in our end of frame",
                  g_timing.interval_ms / g, g_timing.gpu_ms / g, g_timing.dropped, g_timing.wait_ms / n,
                  g_timing.end_ms / n);
    return text;
}

std::string take_stutters() {
    const Timing& w = g_timing;
    const double draws_ms = ticks_ms(w.worst.draw_ticks);
    double calls_ms = 0;
    for (long long ticks : w.worst.call_ticks) calls_ms += ticks_ms(ticks);
    char text[640];
    std::snprintf(text, sizeof(text),
                  "%d stutters; frames shown for 1/2/3/more headset frames: %d/%d/%d/%d; slowest %.1f ms: %.1f ms in %d "
                  "draws (%.1f ms in %d for shadows), %.1f ms in %d checks of textures, %.1f ms waiting for SteamVR, "
                  "%.1f ms in our end of frame, %.1f ms getting the next one ready, %.1f ms in %d uploads, %.1f ms in %d "
                  "shader builds, %.1f ms in %d waits for the GPU, %.1f ms in the rest of Hytale; its slowest call took "
                  "%.1f ms (%s)",
                  w.stutters, w.pace[0], w.pace[1], w.pace[2], w.pace[3], w.worst_ms, draws_ms, w.worst.draws,
                  ticks_ms(w.worst.shadow_ticks), w.worst.shadow_draws, ticks_ms(w.worst.check_ticks), w.worst.checks,
                  w.worst_wait_ms, w.worst_end_ms, w.worst_ready_ms, ticks_ms(w.worst.call_ticks[0]), w.worst.calls[0],
                  ticks_ms(w.worst.call_ticks[1]), w.worst.calls[1], ticks_ms(w.worst.call_ticks[2]), w.worst.calls[2],
                  w.worst_ms - draws_ms - calls_ms - w.worst_wait_ms - w.worst_end_ms - w.worst_ready_ms,
                  ticks_ms(w.worst.slowest_call_ticks), w.worst.slowest_call);
    g_timing = Timing{};
    return text;
}

}  // namespace

HeldGrips held_grips() {
    HeldGrips out;
    const GripPlaces& p = g_places;
    if (!p.known) return out;
    out.key = p.key;
    const Settings& s = *g_context.settings;
    if (const auto& loaded = g_items[item_hand(s)].loaded)
        out.name = loaded->item.info.id, out.regrip = loaded->item.regrip * edit_unit(s),
        out.raised = loaded->item.raised * edit_unit(s);
    const float to_cm = 100.0f / std::max(s.item_size, 0.01f);
    out.two_handed = p.takes_second;
    out.bow = g_held_kind == "bow", out.crossbow = g_held_kind == "crossbow";
    out.other_hand = g_other_known;
    out.other_at = g_other_at * to_cm, out.second_at = p.second_base * to_cm, out.spot_at = p.spot_base * to_cm;
    return out;
}
void show_grip_areas() { g_show_areas = 3; }
void show_hotbar() { g_show_hotbar = 2; }
std::string body_item(const Settings& s, int place) {
    int slots[kBodyPlaces];
    slots_on_body(s, slots);
    const int slot = slots[place];
    if (slot < 0) return "nothing";
    return g_hotbar.known() ? g_hotbar.items[slot].name : "slot " + std::to_string(slot + 1);
}

void end_frame(int pixels_w, int pixels_h, const Settings& settings) {
    LARGE_INTEGER began, waiting;
    QueryPerformanceCounter(&began);
    const stereo::FrameResult world = stereo::end_frame(pixels_w, pixels_h);
    if (g_state != State::Running || !g_gl_ready) return;

    // 1. Show the frame that was just drawn, with the poses it was drawn for.
    const bool drawn = world.stereo && g_hmd_valid;
    g_world_history = (g_world_history << 1) | (drawn ? 1u : 0u);
    const int recent = std::popcount(g_world_history);
    const bool was_world = g_world_frame;
    if (g_world_frame && (recent == 0 || !stereo::wanted())) g_world_frame = false;
    {
        // Every 5 seconds: how the frames went, for diagnosing 3D dropping out.
        static ULONGLONG last = 0;
        static int shown = 0, held = 0;
        if (g_world_frame) ++(drawn ? shown : held);
        const ULONGLONG now = GetTickCount64();
        if (now - last > 5000) {
            if (last && (stereo::wanted() || shown || held)) {
                logf("Timing: %s", take_timing().c_str());
                logf("Stutters: %s", take_stutters().c_str());
            }
            if (last && (stereo::wanted() || shown || held))
                logf("Frames: %s; headset showed the world %d, held the last world frame %d, latched %s, mouse look %s, "
                     "vignette on %d, up to %.0f%% dark",
                     stereo::take_frame_stats().c_str(), shown, held, g_world_latched ? "yes" : "no",
                     g_context.game_relative ? "on" : "off", g_vignette_frames, g_vignette_most * 100);
            else
                stereo::take_frame_stats();
            last = now;
            shown = held = 0;
            g_vignette_frames = 0;
            g_vignette_most = 0;
        }
    }
    // Menus too: Hytale would ignore the laser while another window has focus.
    sdl::set_keep_focus(true);
    if (g_world_frame && !drawn && g_last_world_texture[0]) {
        // A frame without the world in the middle of playing (chunks loading):
        // submit nothing, so SteamVR keeps the last world frame and turns it
        // with your head, instead of flicking to the big screen.
    } else if (drawn && (g_world_frame || recent >= 11)) {
        g_world_frame = true;
        if (!was_world) {
            logf("Showing Hytale's world in 3D");
            set_status("You're in the world. Look around; the stick turns you.");
        }
        ++g_world_frames;
        place_hud(settings, false);
        const bool had_map = g_map.open;
        if (g_map.step(world.page && !g_context.game_relative && !g_context.menu_open, world.map_tiles) != had_map)
            logf(g_map.open ? "Map: open" : "Map: closed");
        g_view.screen = world_screen(settings);
        g_view.sheet = g_view.screen.posed;
        write_on_map(settings);
        if (world.map_tiles) g_map_view = world.map_view;
        g_map_view_known = g_map.open && (g_map_view_known || world.map_tiles);
        if (g_map.open && !had_map) {
            // It should open around you; if not, "centering on you" goes by something wrong.
            Mat4 v;
            Vec3 f, at;
            float right = 0, down = 0;
            if (g_map_view_known && stereo::engine_camera(v, f, at)) {
                map_offset(g_map_view, at.x / 32.0f, at.z / 32.0f, right, down);
                logf("Map: you're %.2f views right and %.2f down of its middle", -right, -down);
            }
        }
        // What you hold there would stick through the paper.
        if (g_view.sheet) g_view.items[settings.left_handed ? 1 : 0].shown = false;
        g_view.floor = false;
        g_view.eye = position_of(g_hmd);
        place_hotbar(settings);
        place_ammo(settings);
        place_wrist(settings);
        // Comfort: the edges darken while the stick moves or turns you.
        const float target = settings.vignette * std::fmax(g_motion, settings.vignette_carried ? g_carried : 0.0f);
        g_vignette += (target - g_vignette) * std::fmin(1.0f, (target > g_vignette ? 6.0f : 3.0f) * g_frame_dt);
        g_view.vignette = g_vignette * 0.85f;
        if (g_view.vignette > 0.01f) ++g_vignette_frames;
        g_vignette_most = std::fmax(g_vignette_most, g_view.vignette);
        g_view.blackout = g_wall_fade.step(g_frame_dt, GetTickCount64());
        g_view.scope = g_scope;
        // The hands follow how bright the world is, so they don't glow at night.
        const float brightness = g_scene.measure_brightness(world.eye_fbo[0], world.width, world.height);
        // Measured every few frames, eased toward on all of them.
        static float target_light = 1;
        if (brightness >= 0) target_light = std::clamp(brightness / 0.35f, 0.08f, 1.0f);
        g_light += (target_light - g_light) * std::fmin(1.0f, 3.0f * g_frame_dt);
        g_view.light = g_light;
        // The line to what Hytale will interact with: along your gaze, as far as the plugin found.
        const uint64_t tick = GetTickCount64();
        const int holder = item_hand(settings);
        Vec3 origin, direction;
        g_view.target = settings.target_line && !g_pack_open && g_plugin_connected && g_aim_distance > 0 && tick - g_aim_at < 500 &&
                        g_hmd_valid && !g_view.hands[holder].laser &&
                        action_ray(settings, g_held_kind == "bow" && g_act.aiming, origin, direction);
        g_view.target_hand = holder;
        g_view.target_from = g_barrel.known && aimed_kind()
                                 ? g_barrel.muzzle
                                 : position_of(g_view.hands[holder].pose * translation(kPalm + Vec3{0, 0, -0.06f}));
        if (g_view.target)
            g_view.target_point = origin + direction * (g_aim_distance / std::max(settings.world_scale, 0.1f));
        show_arc(settings);
        show_anvil(settings);
        show_pack(settings);
        show_gear(settings);
        show_hand_hotbar(settings);
        show_oars(settings);
        show_way_out(settings);
        show_first_steps(settings);
        for (int eye = 0; eye < 2; ++eye) {
            // Your hands in Hytale's own depth, so blocks, the held item and they cover each other.
            Scene::HandDepth depth;
            const bool share = settings.hands_share_depth && !g_pack_open && world.item_depth && g_hmd_valid;
            if (share) {
                const float ws = settings.world_scale;
                depth.fbo = world.item_fbo[eye];
                depth.width = world.item_width;
                depth.height = world.item_height;
                depth.depth_func = world.item_depth_func;
                depth.view_projection = world.item_projection[eye] * scale({ws, ws, ws}) * inverse_rigid(g_hmd);
            }
            g_scene.render_overlay(world.eye_fbo[eye], world.width, world.height, eye_projection_near(eye), eye_view(eye),
                                   g_view, world.hud_texture, share ? &depth : nullptr);
            submit_world(eye, world.eye_fbo[eye], world.width, world.height);
            g_last_world_texture[eye] = world.eye_texture[eye];
        }
        eye_shot::step(world.eye_fbo, world.width, world.height, g_context.menu_open);
    } else {
        if (was_world) {
            // In front of you, wherever you turned to in the world.
            if (g_hmd_valid) place_screen_now(settings);
            logf("Back to the big screen");
            set_status("Hytale is on the big screen. Point at it to use the mouse.");
        }
        g_world_frame = false;
        g_map = {};
        g_view.sheet = false;
        g_wall_fade = {};
        g_view.light = 1;
        g_view.target = g_view.arc = g_view.ammo = g_view.reload_label = g_view.wrist = false;
        g_view.grip_area = g_view.reload_area = 0;
        g_view.loose.clear(), g_view.loose_labels.clear();
        g_view.trails[0].clear(), g_view.trails[1].clear(), g_view.strike.clear();
        for (int hand = 0; hand < 2; ++hand) g_view.hands[hand].placed = g_view.items[hand].shown = false;
        g_scene.capture_window(pixels_w, pixels_h, stereo::virtual_backbuffer());
        if (g_hmd_valid) {
            g_cinema_screen = place_screen(g_anchor_head, g_anchor_forward, settings.screen_distance, settings.screen_width,
                                           g_scene.screen_aspect(), settings.screen_height);
            g_view.screen = g_cinema_screen;
            g_view.floor = settings.show_floor;
            g_view.eye = position_of(g_hmd);
            for (int eye = 0; eye < 2; ++eye) {
                g_scene.render(g_eyes[eye], eye_projection_near(eye), eye_view(eye), g_view);
                submit(eye, g_eyes[eye].texture());
            }
        }
    }

    // 2. Wait for the next frame's poses, then read the controllers and get
    // the next frame's eyes ready before Hytale starts drawing it.
    handle_events();
    if (g_stop_requested) {
        shutdown_now();
        return;
    }
    QueryPerformanceCounter(&waiting);
    ::vr::VRCompositor()->WaitGetPoses(g_poses, ::vr::k_unMaxTrackedDeviceCount, nullptr, 0);
    const ::vr::TrackedDevicePose_t& hmd = g_poses[::vr::k_unTrackedDeviceIndex_Hmd];
    g_hmd_valid = hmd.bPoseIsValid;
    if (g_hmd_valid) g_hmd = from_rows34(hmd.mDeviceToAbsoluteTracking.m);

    LARGE_INTEGER now, frequency;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&frequency);
    note_frame_timing(began, waiting, now);
    float dt = static_cast<float>(now.QuadPart - g_last_frame.QuadPart) / static_cast<float>(frequency.QuadPart);
    g_last_frame = now;
    if (dt > 0.1f) dt = 0.1f;
    g_frame_dt = dt;

    if (g_hmd_valid && !g_world_frame && (!g_screen_placed || g_recenter.exchange(false))) place_screen_now(settings);
    // The laser aims at whatever is showing: the HUD panel or the big screen.
    g_view.screen = g_world_frame ? world_screen(settings) : g_cinema_screen;
    controls(g_context, dt);
    prepare_world(settings, world.stereo);
    send_head(settings);
    send_body(settings);
    send_steps(settings);
    LARGE_INTEGER ready;
    QueryPerformanceCounter(&ready);
    g_ready_ms = ms_between(now, ready);
}

}  // namespace hvr::session
