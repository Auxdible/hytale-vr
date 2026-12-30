// The keys the player gave Hytale's controls, read from Hytale's own settings
// file, so the controllers press those instead of the ones Hytale starts with.
// The file lists only controls that were changed. Platform-free.
#pragma once

#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include "settings.h"

namespace hvr {

// The JSON object a control has in the settings file, without what's around
// it, or "" for a control that was never changed.
inline std::string key_entry(const std::string& json, const std::string& action) {
    const size_t list = json.find("\"InputActions\"");
    const size_t at = list == std::string::npos ? list : json.find("\"" + action + "\"", list);
    const size_t open = at == std::string::npos ? at : json.find('{', at);
    if (open == std::string::npos) return {};
    int depth = 0;
    for (size_t i = open; i < json.size(); ++i) {
        if (json[i] == '{') ++depth;
        else if (json[i] == '}' && --depth == 0) return json.substr(open, i - open + 1);
    }
    return {};
}

struct HytaleKey {
    bool changed = false;  // the player gave this control something else than Hytale starts with
    int key = 0;           // the first plain key of it (an SDL scancode), or 0 for only mouse buttons, a gamepad's or Ctrl+...
};

inline HytaleKey hytale_key(const std::string& json, const std::string& action) {
    HytaleKey out;
    const std::string entry = key_entry(json, action);
    const size_t bindings = entry.find("\"Bindings\"");
    if (bindings == std::string::npos) return out;
    out.changed = true;
    const size_t end = entry.find(']', bindings);
    size_t open = bindings;
    while ((open = entry.find('{', open)) != std::string::npos && open < end) {
        const size_t close = entry.find('}', open);
        const std::string one = entry.substr(open, close - open);
        const auto number = [&](const char* name) {
            const size_t place = one.find(name);
            const size_t colon = place == std::string::npos ? place : one.find(':', place);
            return colon == std::string::npos ? 0 : std::atoi(one.c_str() + colon + 1);
        };
        // Source 0 is the keyboard.
        const int key = number("\"Scancode\"");
        if (number("\"SourceType\"") == 0 && number("\"RequiredModifiers\"") == 0 && key > 0 && key < 512) {
            out.key = key;
            return out;
        }
        open = close;
    }
    return out;
}

// Gives a control a keyboard key in Hytale's settings when the player never
// changed it, for one the controllers need and Hytale has no known key for.
// id: its place in Hytale's list of controls (MoveForwards is 0). Leaves what
// the player chose alone. True when it changed something.
inline bool give_key(std::string& json, const std::string& action, int id, int scancode) {
    if (scancode <= 0 || json.find("\"" + action + "\"") != std::string::npos) return false;
    const std::string entry = "\"" + action + "\": {\"Name\": \"" + action + "\", \"Id\": " + std::to_string(id) +
                              ", \"Bindings\": [{\"SourceType\": 0, \"Scancode\": " + std::to_string(scancode) + "}]}";
    const size_t actions = json.find("\"InputActions\"");
    const size_t open = json.find('{', actions == std::string::npos ? 0 : actions);
    if (open == std::string::npos) return false;
    const size_t next = json.find_first_not_of(" \t\r\n", open + 1);
    const std::string comma = next < json.size() && json[next] == '}' ? "" : ", ";
    json.insert(open + 1, actions == std::string::npos ? "\"InputActions\": {" + entry + "}" + comma : entry + comma);
    return true;
}

// Hytale's names for the controls the VR controls press, and the places in its
// list of those that may need a key.
struct KeyedAction {
    const char* action;
    int Settings::*key;
};
inline constexpr KeyedAction kKeyedActions[] = {
    {"MoveForwards", &Settings::key_forward},
    {"MoveBackwards", &Settings::key_back},
    {"StrafeLeft", &Settings::key_left},
    {"StrafeRight", &Settings::key_right},
    {"Jump", &Settings::key_jump},
    {"Crouch", &Settings::key_crouch},
    {"Sprint", &Settings::key_sprint},
    {"Walk", &Settings::key_walk},
    {"Ability1ItemAction", &Settings::key_ability1},
    {"Ability2ItemAction", &Settings::key_ability2},
    {"Ability3ItemAction", &Settings::key_ability3},
    {"Ability4ItemAction", &Settings::key_ability4},
    {"BlockInteractAction", &Settings::key_interact},
    {"RotateBlock", &Settings::key_rotate_block},
    {"ShowUtilitySlotSelector", &Settings::key_offhand},
    {"ShowEmoteSelector", &Settings::key_emotes},
    {"DropItem", &Settings::key_drop},
    {"Chat", &Settings::key_chat},
    {"SwitchGameMode", &Settings::key_game_mode},
    {"PushToTalk", &Settings::key_talk},
    {"ToggleVoiceChat", &Settings::key_voice},
    {"OpenInventory", &Settings::key_inventory},
    {"OpenMap", &Settings::key_map},
    {"OpenToolsSettings", &Settings::key_creative},
    {"ShowPlayerList", &Settings::key_players},
    {"TakeScreenshot", &Settings::key_screenshot},
};
constexpr int kAbility4Id = 15, kPushToTalkId = 49, kToggleVoiceChatId = 50;

// What the player changed, to lay over the mod's own settings while playing.
// It's never saved there: put back in Hytale, it's back here too.
struct ChangedKeys {
    std::vector<std::pair<int Settings::*, int>> keys;
    int slots[9] = {};                  // the hotbar's, 0 for one that wasn't changed
    std::vector<std::string> no_key;    // changed to something a controller can't press

    void lay_over(Settings& s) const {
        for (const auto& [field, key] : keys) s.*field = key;
        for (int i = 0; i < 9; ++i)
            if (slots[i]) s.key_slots[i] = slots[i];
    }
    bool operator==(const ChangedKeys& o) const {
        for (int i = 0; i < 9; ++i)
            if (slots[i] != o.slots[i]) return false;
        return keys == o.keys && no_key == o.no_key;
    }
};

inline ChangedKeys changed_keys(const std::string& json) {
    ChangedKeys out;
    for (const KeyedAction& it : kKeyedActions) {
        const HytaleKey now = hytale_key(json, it.action);
        if (now.key) out.keys.push_back({it.key, now.key});
        else if (now.changed) out.no_key.push_back(it.action);
    }
    for (int i = 0; i < 9; ++i) {
        const std::string action = "HotbarSlot" + std::to_string(i + 1);
        const HytaleKey now = hytale_key(json, action);
        out.slots[i] = now.key;
        if (now.changed && !now.key) out.no_key.push_back(action);
    }
    return out;
}

// Whether a settings file was read whole, and not while Hytale was writing it.
inline bool whole_json(const std::string& json) {
    const size_t last = json.find_last_not_of(" \t\r\n");
    return last != std::string::npos && json[last] == '}' && json.find('{') != std::string::npos;
}

}  // namespace hvr
