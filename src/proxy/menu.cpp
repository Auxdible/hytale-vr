#include "menu.h"

#include <windows.h>
#include <shellapi.h>

#include <imgui.h>
#include <backends/imgui_impl_opengl3.h>

#include <cstdlib>
#include <string>
#include <utility>

#include "../core/body_grab.h"
#include "../core/item_fixes.h"
#include "../core/two_hands.h"
#include "../core/comfort.h"
#include "app.h"
#include "census.h"
#include "eye_shot.h"
#include "gl_api.h"
#include "log.h"
#include "radial_view.h"
#include "sdl_hooks.h"
#include "stereo.h"
#include "vr_runtime.h"

namespace hvr::menu {
namespace {

bool g_ready = false;
ImFont* g_body = nullptr;
ImFont* g_title = nullptr;
float g_scale = 1.0f;
LARGE_INTEGER g_last{};
bool g_capture_waiting = false;

const ImVec4 kAccent{0.98f, 0.74f, 0.28f, 1.0f};
const ImVec4 kAccentHover{1.0f, 0.82f, 0.42f, 1.0f};
const ImVec4 kAccentActive{0.90f, 0.64f, 0.20f, 1.0f};
const ImVec4 kText{0.93f, 0.94f, 0.96f, 1.0f};
const ImVec4 kDim{0.58f, 0.61f, 0.67f, 1.0f};
const ImVec4 kPanel{0.075f, 0.085f, 0.105f, 0.97f};
const ImVec4 kField{0.14f, 0.15f, 0.18f, 1.0f};
const ImVec4 kFieldHover{0.18f, 0.19f, 0.23f, 1.0f};

void apply_style() {
    ImGuiStyle& style = ImGui::GetStyle();
    style = ImGuiStyle();
    style.WindowRounding = 14;
    style.ChildRounding = 10;
    style.FrameRounding = 8;
    style.GrabRounding = 8;
    style.PopupRounding = 8;
    style.TabRounding = 8;
    style.WindowBorderSize = 1;
    style.FrameBorderSize = 0;
    style.WindowPadding = {22, 20};
    style.FramePadding = {12, 8};
    style.ItemSpacing = {10, 10};
    style.ItemInnerSpacing = {8, 6};
    style.GrabMinSize = 14;
    style.ScrollbarSize = 12;
    style.TabBarBorderSize = 0;
    style.CellPadding = {8, 5};
    ImVec4* c = style.Colors;
    c[ImGuiCol_Text] = kText;
    c[ImGuiCol_TextDisabled] = kDim;
    c[ImGuiCol_WindowBg] = kPanel;
    c[ImGuiCol_PopupBg] = kPanel;
    c[ImGuiCol_Border] = {1, 1, 1, 0.07f};
    c[ImGuiCol_FrameBg] = kField;
    c[ImGuiCol_FrameBgHovered] = kFieldHover;
    c[ImGuiCol_FrameBgActive] = kFieldHover;
    c[ImGuiCol_SliderGrab] = kAccent;
    c[ImGuiCol_SliderGrabActive] = kAccentHover;
    c[ImGuiCol_CheckMark] = kAccent;
    c[ImGuiCol_Button] = kField;
    c[ImGuiCol_ButtonHovered] = kFieldHover;
    c[ImGuiCol_ButtonActive] = {0.22f, 0.23f, 0.28f, 1.0f};
    c[ImGuiCol_Header] = kField;
    c[ImGuiCol_HeaderHovered] = kFieldHover;
    c[ImGuiCol_HeaderActive] = kFieldHover;
    c[ImGuiCol_Tab] = {0, 0, 0, 0};
    c[ImGuiCol_TabHovered] = kFieldHover;
    c[ImGuiCol_TabSelected] = kField;
    c[ImGuiCol_TabSelectedOverline] = kAccent;
    c[ImGuiCol_Separator] = {1, 1, 1, 0.08f};
    c[ImGuiCol_TableBorderLight] = {1, 1, 1, 0.06f};
    c[ImGuiCol_TableRowBgAlt] = {1, 1, 1, 0.025f};
    c[ImGuiCol_NavCursor] = kAccent;
    style.ScaleAllSizes(g_scale);
}

bool file_exists(const char* path) { return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES; }

void init(int pixels_h) {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    float scale = static_cast<float>(pixels_h) / 1080.0f;
    scale = scale < 0.8f ? 0.8f : (scale > 2.2f ? 2.2f : scale);
    g_scale = scale * app::settings().menu_scale;
    const char* regular = "C:\\Windows\\Fonts\\segoeui.ttf";
    const char* semibold = "C:\\Windows\\Fonts\\seguisb.ttf";
    if (file_exists(regular)) g_body = io.Fonts->AddFontFromFileTTF(regular, 18.0f * g_scale);
    if (!g_body) {
        ImFontConfig config;
        config.SizePixels = 15.0f * g_scale;
        g_body = io.Fonts->AddFontDefault(&config);
    }
    if (file_exists(semibold)) g_title = io.Fonts->AddFontFromFileTTF(semibold, 28.0f * g_scale);
    if (!g_title) g_title = g_body;
    apply_style();
    ImGui_ImplOpenGL3_Init("#version 330 core");
    QueryPerformanceCounter(&g_last);
    g_ready = true;
    logf("VR menu ready at scale %.2f", g_scale);
}

ImGuiKey imgui_key(int scancode) {
    if (scancode >= 4 && scancode <= 29) return static_cast<ImGuiKey>(ImGuiKey_A + (scancode - 4));
    switch (scancode) {
        case 40: return ImGuiKey_Enter;
        case 41: return ImGuiKey_Escape;
        case 42: return ImGuiKey_Backspace;
        case 43: return ImGuiKey_Tab;
        case 44: return ImGuiKey_Space;
        case 74: return ImGuiKey_Home;
        case 75: return ImGuiKey_PageUp;
        case 76: return ImGuiKey_Delete;
        case 77: return ImGuiKey_End;
        case 78: return ImGuiKey_PageDown;
        case 79: return ImGuiKey_RightArrow;
        case 80: return ImGuiKey_LeftArrow;
        case 81: return ImGuiKey_DownArrow;
        case 82: return ImGuiKey_UpArrow;
        case 224: return ImGuiKey_LeftCtrl;
        case 225: return ImGuiKey_LeftShift;
        case 226: return ImGuiKey_LeftAlt;
        case 228: return ImGuiKey_RightCtrl;
        case 229: return ImGuiKey_RightShift;
        case 230: return ImGuiKey_RightAlt;
        default: return ImGuiKey_None;
    }
}

void feed_input(float points_to_pixels) {
    ImGuiIO& io = ImGui::GetIO();
    for (const sdl::MenuInput& in : sdl::take_menu_input()) {
        switch (in.kind) {
            case sdl::MenuInput::Motion:
                io.AddMousePosEvent(in.x * points_to_pixels, in.y * points_to_pixels);
                break;
            case sdl::MenuInput::Button: {
                io.AddMousePosEvent(in.x * points_to_pixels, in.y * points_to_pixels);
                const int button = in.button == 1 ? 0 : (in.button == 3 ? 1 : (in.button == 2 ? 2 : -1));
                if (button >= 0) io.AddMouseButtonEvent(button, in.down);
                break;
            }
            case sdl::MenuInput::Wheel:
                io.AddMouseWheelEvent(in.x, in.y);
                break;
            case sdl::MenuInput::Key: {
                if (in.down && in.scancode == 41 && !sdl::rebinding()) {
                    app::set_menu_open(false);
                    break;
                }
                const ImGuiKey key = imgui_key(in.scancode);
                if (key == ImGuiKey_None) break;
                io.AddKeyEvent(key, in.down);
                if (in.scancode == 224 || in.scancode == 228) io.AddKeyEvent(ImGuiMod_Ctrl, in.down);
                if (in.scancode == 225 || in.scancode == 229) io.AddKeyEvent(ImGuiMod_Shift, in.down);
                if (in.scancode == 226 || in.scancode == 230) io.AddKeyEvent(ImGuiMod_Alt, in.down);
                break;
            }
        }
    }
}

// A filled pill with a colored dot, right-aligned on the current line.
void status_pill(const char* label, ImVec4 dot) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 text = ImGui::CalcTextSize(label);
    const float pad_x = 12 * g_scale, pad_y = 5 * g_scale, dot_size = 8 * g_scale;
    const ImVec2 size{text.x + pad_x * 2 + dot_size + 8 * g_scale, text.y + pad_y * 2};
    const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    const ImVec2 min{right - size.x, ImGui::GetCursorScreenPos().y + 6 * g_scale};
    const ImVec2 max{min.x + size.x, min.y + size.y};
    draw->AddRectFilled(min, max, ImGui::GetColorU32(ImVec4{1, 1, 1, 0.06f}), size.y * 0.5f);
    draw->AddCircleFilled({min.x + pad_x + dot_size * 0.5f, (min.y + max.y) * 0.5f}, dot_size * 0.5f, ImGui::GetColorU32(dot));
    draw->AddText({min.x + pad_x + dot_size + 8 * g_scale, min.y + pad_y}, ImGui::GetColorU32(kText), label);
}

bool accent_button(const char* label, ImVec2 size) {
    ImGui::PushStyleColor(ImGuiCol_Button, kAccent);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kAccentHover);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, kAccentActive);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4{0.08f, 0.07f, 0.05f, 1.0f});
    const bool pressed = ImGui::Button(label, size);
    ImGui::PopStyleColor(4);
    return pressed;
}

void hint(const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, kDim);
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
}

bool slider(const char* label, float* value, float min, float max, const char* format) {
    ImGui::TextUnformatted(label);
    ImGui::SameLine(150 * g_scale);
    ImGui::SetNextItemWidth(-1);
    const std::string id = std::string("##") + label;
    return ImGui::SliderFloat(id.c_str(), value, min, max, format, ImGuiSliderFlags_AlwaysClamp);
}

// What hangs at a place on your body: what fits, nothing, or a hotbar slot.
bool grab_place(const std::string& label, int* choice, const Settings& s, int place) {
    const std::string now = session::body_item(s, place);
    const auto name = [&](int value) {
        if (value == kPlaceNothing) return std::string("Nothing");
        if (value == kPlaceAuto) return *choice == kPlaceAuto ? "Auto (" + now + ")" : std::string("Auto");
        const std::string slot = "Slot " + std::to_string(value);
        return *choice == value && now != "slot " + std::to_string(value) ? slot + " (" + now + ")" : slot;
    };
    ImGui::TextUnformatted(label.c_str());
    ImGui::SameLine(150 * g_scale);
    ImGui::SetNextItemWidth(-1);
    bool changed = false;
    if (ImGui::BeginCombo(("##" + label).c_str(), name(*choice).c_str())) {
        for (const int value : {kPlaceAuto, kPlaceNothing, 1, 2, 3, 4, 5, 6, 7, 8, 9})
            if (ImGui::Selectable(name(value).c_str(), value == *choice) && value != *choice) {
                *choice = value;
                changed = true;
                break;
            }
        ImGui::EndCombo();
    }
    return changed;
}

// Moves where your hands go on the item you're holding, kept for that item.
bool grip_areas(Settings& s) {
    static bool open = false;
    ImGui::Checkbox("Set the grips of the item you're holding", &open);
    hint("For any item, also from mods. The yellow areas show while this is on; the changes stay with that item.");
    if (!open) return false;
    const session::HeldGrips held = session::held_grips();
    if (held.key <= 0) {
        hint("Hold an item in a world, then open this menu.");
        return false;
    }
    session::show_grip_areas();
    if (!held.name.empty()) hint(held.name.c_str());
    GripEdit edit = keep_place(grip_edit(s.item_grips, held.key), held.regrip);
    bool changed = false;
    const auto place = [&](const char* id, Vec3& at, float most) {
        ImGui::PushID(id);
        changed |= slider("Forward or back", &at.z, -most, most, "%.1f cm");
        changed |= slider("Up or down", &at.y, -most, most, "%.1f cm");
        changed |= slider("Side to side", &at.x, -most, most, "%.1f cm");
        ImGui::PopID();
    };
    const auto here = [&](const char* label, Vec3& at, Vec3 base) {
        if (!held.other_hand) return;
        if (ImGui::Button(label)) at = held.other_at - base, changed = true;
    };
    ImGui::TextUnformatted("Your hand on the item");
    place("grip", edit.grip, 60);
    changed |= slider("Tip up or down", &edit.tilt, -90.0f, 90.0f, "%.0f deg");
    if (!held.bow) {
        ImGui::TextUnformatted("Your other hand");
        ImGui::SameLine();
        changed |= ImGui::RadioButton("by itself", &edit.second, GripEdit::Auto);
        ImGui::SameLine();
        changed |= ImGui::RadioButton("always", &edit.second, GripEdit::Always);
        ImGui::SameLine();
        changed |= ImGui::RadioButton("never", &edit.second, GripEdit::Never);
        if (held.two_handed) {
            here("Put it where my other hand is", edit.second_at, held.second_at);
            place("second", edit.second_at, 100);
            changed |= slider("Longer", &edit.second_longer, 0.0f, 80.0f, "%.0f cm");
        } else {
            hint("This item is held with one hand. Always lets your other hand hold it too.");
        }
    }
    if (held.bow || held.crossbow) {
        ImGui::TextUnformatted(held.bow ? "The string" : "Where you reload it");
        here(held.bow ? "Put the string where my other hand is" : "Put it where my other hand is##spot", edit.spot,
             held.spot_at);
        place("spot", edit.spot, 60);
    }
    if (ImGui::Button("Put this item's grips back")) edit = GripEdit{}, changed = true;
    if (changed) set_grip_edit(s.item_grips, held.key, edit);
    return changed;
}

void tab_world(Settings& s) {
    bool changed = false;
    changed |= ImGui::Checkbox("See the world in 3D", &s.world_view);
    hint("In a world, Hytale draws every frame once per eye so you stand in it. The main menu and loading "
         "screens use the big screen. Set Hytale's field of view to its maximum so nothing at the edge of your "
         "view gets left out.");
    if (ImGui::Button("Switch to 3D now")) session::force_world();
    ImGui::SameLine();
    hint("if you're in a world and still see the big screen");
    changed |= ImGui::Checkbox("Walk when you move in your room", &s.room_walk);
    hint("Your character steps to where your head is, so leaning and walking around work.");
    changed |= ImGui::Checkbox("Draw hidden terrain too (slow)", &s.no_occlusion);
    hint("Turn on if terrain pops in at the edges of what's in front of it.");
    hint("Hytale hides what its own camera can't see; your eyes see a little more. Costs some speed.");
    changed |= ImGui::Checkbox("Keep the world drawn while you attack", &s.draw_at_gaze);
    hint("Hytale draws what's where you look, also while its camera is turned to what you attack. Turn off if parts "
         "of the world go missing.");
    changed |= ImGui::Checkbox("Faster drawing", &s.batch_draws);
    hint("Draws many things for one eye, then for the other, instead of switching for each one. Turn off if "
         "something looks different in one eye.");
    changed |= ImGui::Checkbox("Smoother shading", &s.smooth_shading);
    hint("Takes the grain out of Hytale's shadows and corners. More work for the graphics card; turn off to compare.");
    changed |= ImGui::Checkbox("Crisp shadows", &s.crisp_shadows);
    hint("Hytale blurs shadows, and close to you the blur can look like gray patches. Turn off for Hytale's softer look.");
    changed |= ImGui::Checkbox("Shadows where blocks meet", &s.corner_shading);
    hint("Hytale darkens corners and the edges between blocks. Turn off if you see dark outlines around blocks.");
    ImGui::Spacing();
    ImGui::TextUnformatted("Comfort");
    ImGui::SameLine(150 * g_scale);
    {
        const Comfort now = comfort_preset(s);
        const std::pair<const char*, Comfort> presets[] = {
            {"Comfortable", Comfort::Comfortable}, {"Balanced", Comfort::Balanced}, {"Off##comfort", Comfort::Off}};
        for (const auto& [label, preset] : presets) {
            if (preset != Comfort::Comfortable) ImGui::SameLine();
            if (ImGui::RadioButton(label, now == preset)) {
                apply_comfort(s, preset);
                changed = true;
            }
        }
    }
    hint("Sets turning, the vignette, the fade inside blocks and steady view in one go. Change any of them below to make it your own.");
    ImGui::TextUnformatted("Turning");
    ImGui::SameLine(150 * g_scale);
    changed |= ImGui::RadioButton("Snap", &s.turn_mode, 0);
    ImGui::SameLine();
    changed |= ImGui::RadioButton("Smooth", &s.turn_mode, 1);
    if (s.turn_mode == 0)
        changed |= slider("Snap angle", &s.snap_degrees, 10.0f, 90.0f, "%.0f deg");
    else
        changed |= slider("Turn speed", &s.smooth_speed, 30.0f, 360.0f, "%.0f deg/s");
    changed |= slider("Comfort vignette", &s.vignette, 0.0f, 1.0f, "%.2f");
    hint("A dark ring around your view while the stick moves or turns you. 0 turns it off.");
    if (s.vignette > 0) {
        changed |= ImGui::Checkbox("Vignette when you fall or glide", &s.vignette_carried);
        hint("Also when something knocks you back: any movement you didn't push the stick for.");
    }
    changed |= ImGui::Checkbox("Fade to black inside blocks", &s.wall_fade);
    hint("When you lean your head into a block or through a wall. Needs the server plugin.");
    changed |= ImGui::Checkbox("Steady view", &s.steady_view);
    hint("Smooths Hytale's camera sway out of the view while you walk.");
    changed |= ImGui::Checkbox("Set Hytale's settings for VR", &s.tune_hytale);
    hint("View bobbing, camera shake and sprint zoom off, and (with Start in VR) field of view 120. Set in "
         "Hytale's own settings file when it starts and closes; takes effect from the next start.");
    ImGui::TextUnformatted("Move by");
    ImGui::SameLine();
    changed |= ImGui::RadioButton("walking", &s.move_mode, 0);
    ImGui::SameLine();
    changed |= ImGui::RadioButton("teleporting", &s.move_mode, 1);
    hint("Teleporting: push the stick forward to aim an arc from that hand, let go to land there, pull back to "
         "cancel. Needs the Hytale VR server plugin on the world; without it, and while you swim, climb, ride or "
         "glide, the stick walks.");
    ImGui::TextUnformatted("Climb with your hands");
    ImGui::SameLine();
    changed |= ImGui::RadioButton("any block", &s.climb_mode, 2);
    ImGui::SameLine();
    changed |= ImGui::RadioButton("ladders and vines", &s.climb_mode, 1);
    ImGui::SameLine();
    changed |= ImGui::RadioButton("off##climb", &s.climb_mode, 0);
    hint("Hold a grip with that hand on a block and pull yourself along. Let go while pulling to leap. Pull a "
         "ledge down to your chest to get up on it. Doors, chests and benches still open. Needs the server plugin.");
    changed |= ImGui::Checkbox("Swim with your arms", &s.swim_strokes);
    hint("In water, pull your hands back to swim where you look, or down to go up. The stick swims too. Needs the "
         "server plugin.");
    changed |= ImGui::Checkbox("Fly gliders with your body", &s.glider_lean);
    hint("Lower one hand to turn that way, tip your hands down to dive and up to slow down. Off, the stick flies them.");
    ImGui::TextUnformatted("The stick walks where");
    ImGui::SameLine();
    changed |= ImGui::RadioButton("you look", &s.move_with, 0);
    ImGui::SameLine();
    changed |= ImGui::RadioButton("your other hand points", &s.move_with, 1);
    changed |= ImGui::Checkbox("Toggle sprint", &s.toggle_sprint);
    hint("Click the stick you move with to sprint; you keep sprinting until you stop moving or click again.");
    changed |= ImGui::Checkbox("Light push walks slowly", &s.walk_softly);
    hint("Push the stick only partway to walk. Uses Hytale's Walk key (Left Alt), with Walk Behavior "
         "on Hold in Hytale's controls, as it is by default.");
    changed |= ImGui::Checkbox("Seated", &s.seated);
    hint("For playing sitting down: you see from your character's eyes, and leaning doesn't crouch or walk.");
    if (!s.seated) {
        changed |= ImGui::Checkbox("Crouch for real", &s.real_crouch);
        if (s.real_crouch) changed |= slider("Crouch depth", &s.crouch_depth, 0.15f, 0.7f, "%.2f m");
    }
    changed |= slider("HUD distance", &s.hud_distance, 0.6f, 5.0f, "%.1f m");
    changed |= slider("HUD width", &s.hud_width, 0.6f, 6.0f, "%.1f m");
    changed |= slider("World scale", &s.world_scale, 0.25f, 4.0f, "%.2fx");
    changed |= ImGui::Checkbox("Sharpness to match the headset", &s.sharpness_auto);
    if (!s.sharpness_auto) changed |= slider("Sharpness", &s.render_scale, 1.0f, 2.5f, "%.2fx window");
    hint(app::render_status().c_str());
    ImGui::Spacing();
    ImGui::TextUnformatted("Hands");
    changed |= ImGui::Checkbox("Your character's arms", &s.character_arms);
    if (s.character_arms) changed |= slider("Hand size", &s.arm_size, 0.2f, 2.0f, "%.2fx");
    changed |= ImGui::Checkbox("Line to what you'll interact with", &s.target_line);
    changed |= ImGui::Checkbox("Use and place where your hand points", &s.aim_actions_by_hand);
    hint("Hytale's camera turns to your hand's target for the moment you click.");
    changed |= ImGui::Checkbox("Held item in your hand", &s.hytale_hand);
    if (s.hytale_hand) {
        changed |= ImGui::Checkbox("Draw items from their own models", &s.real_items);
        hint("With the server plugin, what you hold sits in your hand as a real object. Turn off to have Hytale draw it.");
        changed |= slider("Item size", &s.item_size, 0.2f, 2.0f, "%.2fx");
        changed |= ImGui::Checkbox("Blocks and items hide your hands", &s.hands_share_depth);
        hint("Hands go behind blocks, and your hand and the item cover each other as they really would. Turn off if hands go missing.");
        changed |= ImGui::Checkbox("Hold weapons and tools with both hands", &s.two_hand_grip);
        hint("Put your other hand on the yellow area, hold its grip button, and both hands point the item.");
        changed |= grip_areas(s);
        if (s.character_arms) {
            changed |= slider("Item lean", &s.grip_tilt, -90.0f, 90.0f, "%.0f deg");
            changed |= slider("Item turn", &s.grip_turn, -180.0f, 180.0f, "%.0f deg");
            hint("Lean tips the item forward or back in your fist; turn spins it about its handle.");
            changed |= slider("Bow grip", &s.bow_grip, -0.5f, 0.5f, "%.2f m");
            hint("Moves a bow up or down through your hand; 0 holds it by its middle.");
            // For the odd item held the wrong way round; remembered for that item.
            const int model = stereo::held_item_model();
            if (model > 0) {
                const int how = item_fix(s.item_fixes, model);
                if (ImGui::Button("Spin held item")) changed |= set_item_fix(s.item_fixes, model, how ^ 1);
                ImGui::SameLine();
                if (ImGui::Button("Swap its ends")) changed |= set_item_fix(s.item_fixes, model, how ^ 2);
                hint("Spin turns the item you're holding half a turn about its handle; swap puts its other end in your fist. Kept for that item.");
            }
        } else {
            changed |= slider("Item tilt", &s.item_tilt, -90.0f, 90.0f, "%.0f deg");
            changed |= slider("Item turn", &s.item_turn, -180.0f, 180.0f, "%.0f deg");
        }
    } else {
        changed |= ImGui::Checkbox("Show Hytale's arms and held item", &s.show_arms);
        hint("Stuck to your head as one piece in VR, so they're off by default.");
    }
    hint(session::plugin_connected()
             ? "Server plugin connected: swings hit where your hand is, with no swing animation."
             : "Server plugin not connected: swings are a left click. It's installed for single player worlds.");
    changed |= ImGui::Checkbox("Ammo count beside bows, crossbows and guns", &s.show_ammo);
    changed |= ImGui::Checkbox("Hold the map in your other hand", &s.held_map);
    if (s.held_map) changed |= slider("Map size", &s.held_map_width, 0.3f, 1.2f, "%.2f m");
    changed |= ImGui::Checkbox("Health, stamina and time on your wrist", &s.wrist_display);
    if (s.wrist_display) {
        hint(s.left_handed ? "Turn the back of your right wrist to your eyes, like a watch. Needs the server plugin."
                           : "Turn the back of your left wrist to your eyes, like a watch. Needs the server plugin.");
        changed |= slider("Wrist display size", &s.wrist_width, 0.06f, 0.2f, "%.2f m");
    }
    changed |= ImGui::Checkbox("Hotbar on your other hand", &s.hotbar_on_hand);
    if (s.hotbar_on_hand) {
        changed |= ImGui::Checkbox("Leave the hotbar off the HUD in front of you", &s.hotbar_off_hud);
        bool moved = slider("Hotbar size", &s.hotbar_width, 0.08f, 0.6f, "%.2f m");
        moved |= slider("Hotbar height above your hand", &s.hotbar_height, 0.03f, 0.35f, "%.2f m");
        hint("It's hidden while this menu is open, and shows for a moment when you change it.");
        hint("Where the hotbar is on your monitor, from the off hand's slot to the last one, to cut it out of the HUD:");
        moved |= slider("Hotbar left edge", &s.hotbar_left, 0.0f, 0.95f, "%.2f");
        moved |= slider("Hotbar right edge", &s.hotbar_right, 0.05f, 1.0f, "%.2f");
        moved |= slider("Hotbar top edge", &s.hotbar_top, 0.0f, 0.95f, "%.2f");
        moved |= slider("Hotbar bottom edge", &s.hotbar_bottom, 0.02f, 1.0f, "%.2f");
        if (moved) session::show_hotbar();
        changed |= moved;
    }
    changed |= ImGui::Checkbox("Other players see your arms move", &s.show_hands_to_others);
    hint("Wave, point or hold something up. They need no mod, but the world has to be hosted on your PC, with the "
         "server plugin.");
    changed |= ImGui::Checkbox("Use blocks by grabbing them", &s.grab_blocks);
    hint("Squeeze either grip with your hand at a door, chest, bench or lever to use it, or at a plant to pick it. Your "
         "hand lights up there. Needs the server plugin.");
    changed |= ImGui::Checkbox("Make weapons by hand at the anvil", &s.hand_craft);
    hint("Hold a metal bar and touch the Blacksmith's Anvil with it, touch the weapon you want of those that float up, "
         "then squeeze a grip at the anvil for a hammer and strike the bar. Off, or for anything else: the bench's own "
         "menu. Needs the server plugin.");
    changed |= ImGui::Checkbox("Grab items off your body", &s.body_grab);
    if (s.body_grab) {
        changed |= ImGui::Checkbox("Show them on your body", &s.show_gear);
        hint("Your sword and tools hang at your sides, your bow on your back. Needs the server plugin.");
        hint("Squeeze the grip with a hand behind your shoulder to take out what hangs there. At your side, squeeze and "
             "pull it out. The same grab again puts it back and takes out what you held before.");
        const char* main = s.left_handed ? "Left" : "Right";
        const char* other = s.left_handed ? "Right" : "Left";
        changed |= grab_place(std::string(main) + " shoulder", &s.grab_shoulder, s, kMainShoulder);
        changed |= grab_place(std::string(other) + " shoulder", &s.grab_other_shoulder, s, kOtherShoulder);
        changed |= grab_place(std::string(main) + " hip", &s.grab_hip, s, kMainHip);
        changed |= grab_place(std::string(other) + " hip", &s.grab_other_hip, s, kOtherHip);
        changed |= slider("Hips below your eyes", &s.hip_drop, 0.4f, 0.9f, "%.2f m");
    }
    changed |= ImGui::Checkbox("Aim with your hand", &s.aim_with_hand);
    hint("Hytale aims, breaks and places where your right controller points instead of where you look.");
    changed |= ImGui::Checkbox("Swing to hit", &s.swing_to_hit);
    if (s.swing_to_hit) changed |= slider("Swing speed", &s.swing_speed, 0.8f, 6.0f, "%.1f m/s");
    changed |= ImGui::Checkbox("Streak behind swings and trigger attacks", &s.swing_trail);
    changed |= ImGui::Checkbox("The trigger strikes at once", &s.trigger_strikes);
    hint("With a weapon. Keep the trigger down to charge its held move after that. Off, Hytale strikes as you let go.");
    changed |= ImGui::Checkbox("Swing or throw to let go of a charge", &s.swing_releases_charge);
    hint("Hold the trigger to charge a sword's thrust, a throw or a cast, then swing or throw to let it go.");
    changed |= ImGui::Checkbox("Throw with your arm", &s.throw_by_hand);
    if (s.throw_by_hand) {
        hint("Hold the trigger, throw, and let go: a spear, a bomb or a kunai leaves your hand the way and as fast as "
             "it moved. Needs the server plugin.");
        changed |= slider("Throwing strength", &s.throw_strength, 0.5f, 2.0f, "%.1fx");
    }
    changed |= ImGui::Checkbox("Catch thrown things", &s.catch_thrown);
    hint("Squeeze the grip of an empty hand as a spear, a bomb or a stone flies past it.");
    changed |= ImGui::Checkbox("Raise a shield to block", &s.raise_shield);
    changed |= ImGui::Checkbox("Parry by moving", &s.parry);
    hint("Move your weapon or shield into a blow to stop it. It costs no stamina.");
    changed |= ImGui::Checkbox("Hold it in front of you while blocking", &s.guard_pose);
    hint("Your shield turns to face ahead and your weapon crosses in front of you, as Hytale's characters block.");
    changed |= ImGui::Checkbox("Take arrows from over your shoulder", &s.back_arrows);
    hint("With a bow out, pull the trigger behind your shoulder, keep it down and bring the arrow to the string. "
         "Taking the string itself still works too.");
    changed |= ImGui::Checkbox("Bows are ready as fast as you pull", &s.quick_bow);
    hint("Off, a full shot takes Hytale's own 1.2 seconds, however fast you pull. Needs the server plugin.");
    changed |= ImGui::Checkbox("Point a crossbow at the floor to reload", &s.crossbow_floor_reload);
    changed |= ImGui::Checkbox("Touch a crossbow's yellow spot to reload", &s.crossbow_touch_reload);
    changed |= slider("Spyglass zoom", &s.spyglass_zoom, 1.0f, 8.0f, "%.1fx");
    hint("Raise a spyglass to your eye to look through it.");
    if (changed) app::settings_changed();
    ImGui::Spacing();
    if (ImGui::Button("Recenter")) session::recenter();
    ImGui::SameLine();
    hint(s.swap_sticks ? "or click the left stick" : "or click the right stick");
    ImGui::Spacing();
    hint(("Renderer: " + stereo::summary()).c_str());
}

void tab_screen(Settings& s) {
    bool changed = false;
    changed |= slider("Distance", &s.screen_distance, 0.8f, 8.0f, "%.1f m");
    changed |= slider("Width", &s.screen_width, 0.8f, 12.0f, "%.1f m");
    changed |= slider("Height", &s.screen_height, -1.5f, 2.0f, "%+.2f m");
    changed |= ImGui::Checkbox("Show the floor grid", &s.show_floor);
    if (changed) app::settings_changed();
    ImGui::Spacing();
    if (ImGui::Button("Recenter screen")) session::recenter();
    ImGui::SameLine();
    hint(s.swap_sticks ? "or click the left stick" : "or click the right stick");
}

void tab_controls(Settings& s) {
    bool changed = false;
    changed |= ImGui::Checkbox("Play with controllers", &s.controller_input);
    changed |= ImGui::Checkbox("Left-handed (laser on the left hand)", &s.left_handed);
    changed |= ImGui::Checkbox("Swap the sticks", &s.swap_sticks);
    hint("The right stick moves you and the left one turns, along with their clicks.");
    changed |= ImGui::Checkbox("Type with SteamVR's keyboard", &s.vr_keyboard);
    hint("In a menu, click a text box, then the stick you move with. For chat, hold Y and pick Chat. B closes it.");
    if (session::state() == session::State::Running && ImGui::Button("Open chat now")) {
        session::open_chat();
        app::set_menu_open(false);
    }
    changed |= ImGui::Checkbox("Hold Y for more actions", &s.radial_menu);
    hint("Chat, commands, map, player list, drop, off hand item and creative tools: hold Y, push the right stick toward one, let go "
         "of Y. A tap of Y still opens this menu.");
    changed |= slider("Look speed", &s.look_speed, 100.0f, 4000.0f, "%.0f");
    changed |= slider("Stick deadzone", &s.deadzone, 0.0f, 0.6f, "%.2f");
    changed |= slider("Vibration strength", &s.haptics, 0.0f, 1.5f, "%.2f");
    hint("How strongly the controllers buzz. 0 turns it off.");
    if (s.haptics > 0) {
        changed |= ImGui::Checkbox("Buzz when you take damage", &s.damage_buzz);
        hint("Both controllers, harder for a bigger hit. Needs the server plugin from the same build.");
    }
    if (changed) app::settings_changed();
    ImGui::Spacing();
    const bool swap = s.swap_sticks;
    const char* rows[][2] = {
        {"Laser + trigger", "Click what you point at"},
        {"Right trigger", "Attack / break (left click)"},
        {"Left trigger", "Use / place (right click)"},
        {swap ? "Right stick" : "Left stick", "Move (a light push walks slowly), click to sprint"},
        {swap ? "Right stick click in menus" : "Left stick click in menus", "Keyboard, for the text box you clicked"},
        {swap ? "Left stick" : "Right stick", "Turn (in the world), look, or scroll in menus"},
        {"A", "Jump"},
        {"B", "Back (Esc)"},
        {"X", "Inventory"},
        {"Y", "Tap: this VR menu. Hold: chat, map, drop and more"},
        {"Left grip", "Crouch"},
        {"Other hand's grip, on a yellow area", "Hold a weapon or tool with both hands"},
        {"Trigger on a bow's yellow string", "Take the string; pull back and let go to shoot"},
        {"Either grip, behind a shoulder", "Take out the weapon that hangs there; again to put it back"},
        {s.left_handed ? "Left grip at your side, then pull" : "Right grip at your side, then pull", "Take out the sword or tool there; again to put it back"},
        {"Either grip, at a door, chest, bench or plant", "Use or pick it"},
        {"Right grip (tap)", "Interact with what you look at: benches, doors, chests, mounts"},
        {"Right grip + A / B / X / Y", "Ability 1 / 2 / 3 / 4"},
        {swap ? "Right grip + left stick" : "Right grip + right stick", "Click to pick a block, left or right to rotate it"},
        {swap ? "Right grip + left stick up or down" : "Right grip + right stick up or down",
         "Next item in your other hand (shield, torch)"},
        {swap ? "Right grip + right stick click" : "Right grip + left stick click", "Chat, with the keyboard"},
        {swap ? "Left stick up / down" : "Right stick up / down", "Previous or next hotbar slot"},
        {swap ? "Left stick click" : "Right stick click", "Recenter"},
    };
    if (ImGui::BeginTable("controls", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH)) {
        ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthFixed, 170 * g_scale);
        ImGui::TableSetupColumn("Action");
        for (const auto& row : rows) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::PushStyleColor(ImGuiCol_Text, kDim);
            ImGui::TextUnformatted(row[0]);
            ImGui::PopStyleColor();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(row[1]);
        }
        ImGui::EndTable();
    }
}

void tab_general(Settings& s) {
    bool changed = false;
    changed |= ImGui::Checkbox("Start in VR when Hytale opens", &s.vr_enabled);
    changed |= ImGui::Checkbox("Turn off vsync while in VR (smoother)", &s.vsync_off_in_vr);
    if (changed) app::settings_changed();

    ImGui::Spacing();
    ImGui::TextUnformatted("Menu key");
    ImGui::SameLine(150 * g_scale);
    if (sdl::rebinding()) {
        ImGui::Button("Press a key...  (Esc cancels)");
    } else if (ImGui::Button(sdl::scancode_name(s.menu_key).c_str())) {
        sdl::begin_rebind();
    }
    const int rebound = sdl::take_rebind_result();
    if (rebound > 0) {
        s.menu_key = rebound;
        sdl::set_menu_key(rebound);
        app::settings_changed();
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    ImGui::TextUnformatted("Renderer log");
    hint("Real 3D from Hytale's own renderer is built from this log. Capture one while you're in a world.");
    if (census::capture_pending()) {
        ImGui::BeginDisabled();
        ImGui::Button("Capturing...");
        ImGui::EndDisabled();
        g_capture_waiting = true;
    } else if (ImGui::Button("Capture renderer log")) {
        census::request_capture();
        g_capture_waiting = true;
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(eye_shot::pending());
    if (ImGui::Button(eye_shot::pending() ? "Close the menu..." : "Save what my eyes see")) eye_shot::request();
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Open logs folder")) ShellExecuteW(nullptr, L"open", log_dir().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    const std::wstring last = census::last_capture_path();
    if (g_capture_waiting && !census::capture_pending() && !last.empty()) {
        const auto slash = last.find_last_of(L'\\');
        hint(("Saved " + narrow(last.substr(slash + 1))).c_str());
    }
    ImGui::Spacing();
    hint(("Hytale VR " HVR_VERSION ", " + std::to_string(census::programs_linked()) + " shaders seen, " +
          std::to_string(census::draws_last_frame()) + " draws last frame").c_str());
}

void draw_window() {
    Settings& s = app::settings();
    const ImGuiIO& io = ImGui::GetIO();
    const float width = 600 * g_scale;
    ImGui::SetNextWindowPos({io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f}, ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::SetNextWindowSize({width, 0});
    ImGui::Begin("Hytale VR", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings);

    const session::State state = session::state();
    const char* pill = "VR off";
    ImVec4 dot{0.45f, 0.48f, 0.53f, 1};
    if (state == session::State::Starting) {
        pill = "Starting";
        dot = kAccent;
    } else if (state == session::State::Running) {
        pill = "In VR";
        dot = {0.35f, 0.85f, 0.55f, 1};
    } else if (state == session::State::Failed) {
        pill = "Problem";
        dot = {0.95f, 0.38f, 0.35f, 1};
    }
    status_pill(pill, dot);
    ImGui::PushFont(g_title);
    ImGui::TextUnformatted("Hytale VR");
    ImGui::PopFont();
    hint(session::status_text().c_str());
    ImGui::Spacing();

    const ImVec2 big{-1, 48 * g_scale};
    if (state == session::State::Running || state == session::State::Starting) {
        if (ImGui::Button(state == session::State::Starting ? "Cancel" : "Exit VR", big)) {
            session::request_stop();
            s.vr_enabled = false;
            app::settings_changed();
        }
    } else if (accent_button(state == session::State::Failed ? "Try again" : "Enter VR", big)) {
        session::request_start();
        s.vr_enabled = true;
        app::settings_changed();
    }
    ImGui::Spacing();

    if (ImGui::BeginTabBar("tabs")) {
        if (ImGui::BeginTabItem("World")) {
            tab_world(s);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Screen")) {
            tab_screen(s);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Controls")) {
            tab_controls(s);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("General")) {
            tab_general(s);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }

    ImGui::Spacing();
    ImGui::Separator();
    const std::string footer = sdl::scancode_name(s.menu_key) + " or Y on the left controller closes this menu";
    const float text_width = ImGui::CalcTextSize(footer.c_str()).x;
    ImGui::SetCursorPosX((ImGui::GetWindowSize().x - text_width) * 0.5f);
    ImGui::PushStyleColor(ImGuiCol_Text, kDim);
    ImGui::TextUnformatted(footer.c_str());
    ImGui::PopStyleColor();
    ImGui::End();
}

void begin(int pixels_w, int pixels_h, float framebuffer_scale) {
    if (!g_ready) init(pixels_h);
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = {static_cast<float>(pixels_w), static_cast<float>(pixels_h)};
    io.DisplayFramebufferScale = {framebuffer_scale, framebuffer_scale};
    LARGE_INTEGER now, frequency;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&frequency);
    float dt = static_cast<float>(now.QuadPart - g_last.QuadPart) / static_cast<float>(frequency.QuadPart);
    g_last = now;
    io.DeltaTime = dt > 0 && dt < 0.25f ? dt : 1.0f / 60.0f;
}

void finish(unsigned target_fbo, unsigned extra_fbo) {
    ImGui::Render();
    // The backend sets the viewport from DisplaySize * DisplayFramebufferScale.
    glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, target_fbo);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    if (extra_fbo) {
        glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, extra_fbo);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    }
}

}  // namespace

void render(int pixels_w, int pixels_h, float points_to_pixels, unsigned target_fbo, float framebuffer_scale,
            unsigned extra_fbo) {
    if (pixels_w <= 0 || pixels_h <= 0) return;
    begin(pixels_w, pixels_h, framebuffer_scale);
    feed_input(points_to_pixels);
    ImGui_ImplOpenGL3_NewFrame();
    ImGui::NewFrame();
    draw_window();
    finish(target_fbo, extra_fbo);
}

void render_radial(int pixels_w, int pixels_h, const session::Radial& shown, unsigned target_fbo, float framebuffer_scale,
                   unsigned extra_fbo) {
    if (pixels_w <= 0 || pixels_h <= 0) return;
    begin(pixels_w, pixels_h, framebuffer_scale);
    ImGui_ImplOpenGL3_NewFrame();
    ImGui::NewFrame();
    const float w = static_cast<float>(pixels_w), h = static_cast<float>(pixels_h), radius = 0.3f * h;
    draw_radial(ImGui::GetForegroundDrawList(), g_title, radius * 0.12f, {w * 0.5f, h * 0.5f}, radius, shown.hover,
                shown.labels, shown.middle.c_str(), shown.marked);
    finish(target_fbo, extra_fbo);
}

}  // namespace hvr::menu
