#include "settings.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <sstream>

#include "radial.h"

namespace hvr {
namespace {

template <typename Visit>
void visit_fields(Settings& s, Visit&& visit) {
    visit("vr_enabled", s.vr_enabled);
    visit("vsync_off_in_vr", s.vsync_off_in_vr);
    visit("world_view", s.world_view);
    visit("room_walk", s.room_walk);
    visit("draw_hidden_terrain", s.no_occlusion);  // "no_occlusion" was on by default, and slow
    visit("batch_draws", s.batch_draws);
    visit("draw_at_gaze", s.draw_at_gaze);
    visit("smooth_shading", s.smooth_shading);
    visit("crisp_shadows", s.crisp_shadows);
    visit("corner_shading", s.corner_shading);
    visit("hud_distance", s.hud_distance);
    visit("hud_width", s.hud_width);
    visit("world_scale", s.world_scale);
    visit("sharpness", s.render_scale);
    visit("sharpness_auto", s.sharpness_auto);
    visit("show_arms", s.show_arms);
    visit("hytale_hand", s.hytale_hand);
    visit("real_items", s.real_items);
    visit("held_item_size", s.item_size);  // "item_scale" was for the item without a hand to hold it
    visit("item_turn", s.item_turn);
    visit("item_tilt", s.item_tilt);
    visit("grip_tilt", s.grip_tilt);
    visit("grip_turn", s.grip_turn);
    visit("bow_grip_offset", s.bow_grip);
    visit("hands_share_depth", s.hands_share_depth);
    visit("two_hand_grip", s.two_hand_grip);
    visit("item_fixes", s.item_fixes);
    visit("item_grips", s.item_grips);
    visit("character_arms", s.character_arms);
    visit("target_line", s.target_line);
    visit("aim_actions_by_hand", s.aim_actions_by_hand);
    visit("hand_scale", s.arm_size);  // was "hand_size", at twice this (see parse_settings)
    visit("show_ammo", s.show_ammo);
    visit("hotbar_on_hand", s.hotbar_on_hand);
    visit("hud_bottom", s.hud_bottom);
    visit("wrist_display", s.wrist_display);
    visit("wrist_width", s.wrist_width);
    visit("hotbar_width", s.hotbar_width);
    visit("hotbar_height", s.hotbar_height);
    visit("touch_hotbar", s.touch_hotbar);
    visit("hotbar_left", s.hotbar_left);
    visit("hotbar_right", s.hotbar_right);
    visit("hotbar_top", s.hotbar_top);
    visit("hotbar_bottom", s.hotbar_bottom);
    visit("body_grab", s.body_grab);
    visit("grab_shoulder", s.grab_shoulder);
    visit("grab_other_shoulder", s.grab_other_shoulder);
    visit("grab_hip", s.grab_hip);
    visit("grab_other_hip", s.grab_other_hip);
    visit("show_gear", s.show_gear);
    visit("hip_drop", s.hip_drop);
    visit("backpack", s.backpack);
    visit("pack_size", s.pack_size);
    visit("chest_by_hand", s.chest_by_hand);
    visit("held_map", s.held_map);
    visit("held_map_width", s.held_map_width);
    visit("map_hints", s.map_hints);
    visit("swing_to_hit", s.swing_to_hit);
    visit("swing_speed", s.swing_speed);
    visit("both_fists", s.both_fists);
    visit("swing_trail", s.swing_trail);
    visit("vignette", s.vignette);
    visit("vignette_carried", s.vignette_carried);
    visit("wall_fade", s.wall_fade);
    visit("steady_view", s.steady_view);
    visit("tune_hytale", s.tune_hytale);
    visit("toggle_sprint", s.toggle_sprint);
    visit("walk_softly", s.walk_softly);
    visit("move_mode", s.move_mode);
    visit("climb_mode", s.climb_mode);
    visit("stay_off_benches", s.stay_off_benches);
    visit("swim_strokes", s.swim_strokes);
    visit("row_boats", s.row_boats);
    visit("pull_to_row", s.pull_to_row);
    visit("row_power", s.row_power);
    visit("turn_with_boat", s.turn_with_boat);
    visit("glider_lean", s.glider_lean);
    visit("glider_level", s.glider_level);
    visit("move_with", s.move_with);
    visit("seated", s.seated);
    visit("real_crouch", s.real_crouch);
    visit("crouch_depth", s.crouch_depth);
    visit("aim_with_hand", s.aim_with_hand);
    visit("turn_mode", s.turn_mode);
    visit("snap_degrees", s.snap_degrees);
    visit("smooth_speed", s.smooth_speed);
    visit("screen_distance", s.screen_distance);
    visit("screen_width", s.screen_width);
    visit("screen_height", s.screen_height);
    visit("show_floor", s.show_floor);
    visit("controller_input", s.controller_input);
    visit("left_handed", s.left_handed);
    visit("swap_sticks", s.swap_sticks);
    visit("haptics", s.haptics);
    visit("damage_buzz", s.damage_buzz);
    visit("look_speed", s.look_speed);
    visit("deadzone", s.deadzone);
    visit("key_jump", s.key_jump);
    visit("key_sprint", s.key_sprint);
    visit("key_crouch", s.key_crouch);
    visit("key_walk", s.key_walk);
    visit("key_inventory", s.key_inventory);
    visit("key_interact", s.key_interact);
    visit("key_forward", s.key_forward);
    visit("key_back", s.key_back);
    visit("key_left", s.key_left);
    visit("key_right", s.key_right);
    visit("key_ability1", s.key_ability1);
    visit("key_ability2", s.key_ability2);
    visit("key_ability3", s.key_ability3);
    visit("key_ability4", s.key_ability4);
    visit("key_rotate_block", s.key_rotate_block);
    visit("key_offhand", s.key_offhand);
    visit("key_chat", s.key_chat);
    visit("vr_keyboard", s.vr_keyboard);
    visit("radial_menu", s.radial_menu);
    visit("key_map", s.key_map);
    visit("key_players", s.key_players);
    visit("key_drop", s.key_drop);
    visit("key_creative", s.key_creative);
    visit("key_emotes", s.key_emotes);
    visit("key_game_mode", s.key_game_mode);
    visit("key_screenshot", s.key_screenshot);
    visit("key_talk", s.key_talk);
    visit("key_voice", s.key_voice);
    visit("talk_button", s.talk_button);
    visit("radial_shown", s.radial_shown);
    visit("first_steps", s.first_steps);
    visit("swing_releases_charge", s.swing_releases_charge);
    visit("throw_by_hand", s.throw_by_hand);
    visit("throw_strength", s.throw_strength);
    visit("grab_blocks", s.grab_blocks);
    visit("hand_craft", s.hand_craft);
    visit("catch_thrown", s.catch_thrown);
    visit("parry", s.parry);
    visit("show_hands_to_others", s.show_hands_to_others);
    visit("back_arrows", s.back_arrows);
    visit("trigger_strikes", s.trigger_strikes);
    visit("raise_shield", s.raise_shield);
    visit("guard_pose", s.guard_pose);
    visit("quick_bow", s.quick_bow);
    visit("crossbow_floor_reload", s.crossbow_floor_reload);
    visit("crossbow_string_reload", s.crossbow_string_reload);
    visit("eat_by_hand", s.eat_by_hand);
    visit("raise_spyglass", s.raise_spyglass);
    visit("spyglass_zoom", s.spyglass_zoom);
    visit("menu_key", s.menu_key);
    visit("menu_scale", s.menu_scale);
}

std::string trim(const std::string& text) {
    const auto begin = text.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) return {};
    const auto end = text.find_last_not_of(" \t\r\n");
    return text.substr(begin, end - begin + 1);
}

void assign(bool& field, const std::string& value) {
    field = value == "1" || value == "true" || value == "yes" || value == "on";
}
void assign(int& field, const std::string& value) {
    char* end = nullptr;
    const long parsed = std::strtol(value.c_str(), &end, 10);
    if (end != value.c_str()) field = static_cast<int>(parsed);
}
void assign(std::string& field, const std::string& value) { field = value; }
void assign(float& field, const std::string& value) {
    char* end = nullptr;
    const float parsed = std::strtof(value.c_str(), &end);
    if (end != value.c_str()) field = parsed;
}

std::string text_of(bool value) { return value ? "true" : "false"; }
std::string text_of(int value) { return std::to_string(value); }
std::string text_of(const std::string& value) { return value; }
std::string text_of(float value) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.5g", value);
    return buffer;
}

int clamp_key(int key, int fallback) { return key > 0 && key < 512 ? key : fallback; }

}  // namespace

void clamp(Settings& s) {
    const Settings defaults;
    s.hud_distance = std::clamp(s.hud_distance, 0.6f, 5.0f);
    s.hud_width = std::clamp(s.hud_width, 0.6f, 6.0f);
    s.row_power = std::clamp(s.row_power, 0.5f, 2.0f);
    s.world_scale = std::clamp(s.world_scale, 0.25f, 4.0f);
    s.render_scale = std::clamp(s.render_scale, 1.0f, 2.5f);
    s.hotbar_width = std::clamp(s.hotbar_width, 0.08f, 0.6f);
    s.wrist_width = std::clamp(s.wrist_width, 0.06f, 0.2f);
    s.hotbar_height = std::clamp(s.hotbar_height, 0.03f, 0.35f);
    s.held_map_width = std::clamp(s.held_map_width, 0.3f, 1.2f);
    s.hotbar_left = std::clamp(s.hotbar_left, 0.0f, 0.95f);
    s.hotbar_right = std::clamp(s.hotbar_right, s.hotbar_left + 0.05f, 1.0f);
    s.hotbar_top = std::clamp(s.hotbar_top, 0.0f, 0.95f);
    s.hotbar_bottom = std::clamp(s.hotbar_bottom, s.hotbar_top + 0.02f, 1.0f);
    for (int* place : {&s.grab_shoulder, &s.grab_other_shoulder, &s.grab_hip, &s.grab_other_hip})
        *place = std::clamp(*place, -1, 9);
    s.hip_drop = std::clamp(s.hip_drop, 0.4f, 0.9f);
    s.pack_size = std::clamp(s.pack_size, 0.7f, 1.5f);
    s.swing_speed = std::clamp(s.swing_speed, 0.8f, 6.0f);
    s.vignette = std::clamp(s.vignette, 0.0f, 1.0f);
    s.move_mode = std::clamp(s.move_mode, 0, 1);
    s.hud_bottom = std::clamp(s.hud_bottom, 0, 2);
    s.climb_mode = std::clamp(s.climb_mode, 0, 2);
    s.move_with = std::clamp(s.move_with, 0, 1);
    s.crouch_depth = std::clamp(s.crouch_depth, 0.15f, 0.7f);
    s.item_size = std::clamp(s.item_size, 0.2f, 2.0f);
    s.item_tilt = std::clamp(s.item_tilt, -90.0f, 90.0f);
    s.item_turn = std::clamp(s.item_turn, -180.0f, 180.0f);
    s.glider_level = std::clamp(s.glider_level, 0.0f, 70.0f);
    s.grip_tilt = std::clamp(s.grip_tilt, -90.0f, 90.0f);
    s.grip_turn = std::clamp(s.grip_turn, -180.0f, 180.0f);
    s.bow_grip = std::clamp(s.bow_grip, -0.5f, 0.5f);
    s.arm_size = std::clamp(s.arm_size, 0.2f, 2.0f);
    s.turn_mode = std::clamp(s.turn_mode, 0, 1);
    s.snap_degrees = std::clamp(s.snap_degrees, 10.0f, 90.0f);
    s.smooth_speed = std::clamp(s.smooth_speed, 30.0f, 360.0f);
    s.screen_distance = std::clamp(s.screen_distance, 0.8f, 8.0f);
    s.screen_width = std::clamp(s.screen_width, 0.8f, 12.0f);
    s.screen_height = std::clamp(s.screen_height, -1.5f, 2.0f);
    s.look_speed = std::clamp(s.look_speed, 100.0f, 4000.0f);
    s.haptics = std::clamp(s.haptics, 0.0f, 1.5f);
    s.deadzone = std::clamp(s.deadzone, 0.0f, 0.6f);
    s.menu_scale = std::clamp(s.menu_scale, 0.6f, 2.0f);
    s.spyglass_zoom = std::clamp(s.spyglass_zoom, 1.5f, 8.0f);
    s.key_jump = clamp_key(s.key_jump, defaults.key_jump);
    s.key_sprint = clamp_key(s.key_sprint, defaults.key_sprint);
    s.key_crouch = clamp_key(s.key_crouch, defaults.key_crouch);
    s.key_walk = s.key_walk == 0 ? 0 : clamp_key(s.key_walk, defaults.key_walk);
    s.key_inventory = clamp_key(s.key_inventory, defaults.key_inventory);
    s.key_interact = clamp_key(s.key_interact, defaults.key_interact);
    s.key_forward = clamp_key(s.key_forward, defaults.key_forward);
    s.key_back = clamp_key(s.key_back, defaults.key_back);
    s.key_left = clamp_key(s.key_left, defaults.key_left);
    s.key_right = clamp_key(s.key_right, defaults.key_right);
    s.key_ability1 = clamp_key(s.key_ability1, defaults.key_ability1);
    s.key_ability2 = clamp_key(s.key_ability2, defaults.key_ability2);
    s.key_ability3 = clamp_key(s.key_ability3, defaults.key_ability3);
    s.key_ability4 = s.key_ability4 == 0 ? 0 : clamp_key(s.key_ability4, defaults.key_ability4);
    s.key_rotate_block = clamp_key(s.key_rotate_block, defaults.key_rotate_block);
    s.key_offhand = s.key_offhand == 0 ? 0 : clamp_key(s.key_offhand, defaults.key_offhand);
    s.key_chat = s.key_chat == 0 ? 0 : clamp_key(s.key_chat, defaults.key_chat);
    s.key_map = clamp_key(s.key_map, defaults.key_map);
    s.key_players = clamp_key(s.key_players, defaults.key_players);
    s.key_drop = clamp_key(s.key_drop, defaults.key_drop);
    s.key_creative = clamp_key(s.key_creative, defaults.key_creative);
    s.key_emotes = clamp_key(s.key_emotes, defaults.key_emotes);
    s.key_game_mode = clamp_key(s.key_game_mode, defaults.key_game_mode);
    s.key_screenshot = clamp_key(s.key_screenshot, defaults.key_screenshot);
    s.key_talk = s.key_talk == 0 ? 0 : clamp_key(s.key_talk, defaults.key_talk);
    s.key_voice = s.key_voice == 0 ? 0 : clamp_key(s.key_voice, defaults.key_voice);
    if (radial_slices(s.radial_shown).size() < 2) s.radial_shown = kRadialUsual;
    s.menu_key = clamp_key(s.menu_key, defaults.menu_key);
}

Settings parse_settings(const std::string& text) {
    Settings s;
    float old_hand_size = 0;
    bool has_hand_scale = false;
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        const auto equals = line.find('=');
        if (equals == std::string::npos) continue;
        const std::string key = trim(line.substr(0, equals));
        const std::string value = trim(line.substr(equals + 1));
        visit_fields(s, [&](const char* name, auto& field) {
            if (key == name) assign(field, value);
        });
        if (key == "hand_size") assign(old_hand_size, value);
        if (key == "hand_scale") has_hand_scale = true;
    }
    // Hands were twice too big: settings saved before that changed get half
    // the size they had.
    if (!has_hand_scale && old_hand_size > 0) s.arm_size = old_hand_size * 0.5f;
    // A zoom of 1 was how the spyglass at your eye was turned off.
    if (s.spyglass_zoom <= 1.01f) s.raise_spyglass = false, s.spyglass_zoom = Settings{}.spyglass_zoom;
    // The hotbar's piece of the HUD used to leave out the off hand's slot and the
    // top of the hearts. Where it wasn't changed by hand it takes the new place,
    // with the slots as big as they were.
    if (s.hotbar_left == 0.31f && s.hotbar_right == 0.69f && s.hotbar_top == 0.88f && s.hotbar_bottom == 0.995f) {
        const Settings defaults;
        s.hotbar_left = defaults.hotbar_left;
        s.hotbar_top = defaults.hotbar_top;
        s.hotbar_width *= (defaults.hotbar_right - defaults.hotbar_left) / 0.38f;
    }
    // After that it still cut off the top of the item's name, which shows when you pick a slot.
    if (s.hotbar_left == 0.2604f && s.hotbar_right == 0.69f && s.hotbar_top == 0.862f && s.hotbar_bottom == 0.995f)
        s.hotbar_top = Settings{}.hotbar_top;
    clamp(s);
    return s;
}

std::string format_settings(const Settings& settings) {
    Settings s = settings;
    std::string out = "# Hytale VR settings. Change these in game from the VR menu.\n";
    visit_fields(s, [&](const char* name, auto& field) {
        out += name;
        out += " = ";
        out += text_of(field);
        out += "\n";
    });
    return out;
}

}  // namespace hvr
