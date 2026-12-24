// Held items turned around from the menu, remembered in Settings::item_fixes.
#pragma once

#include <cstdint>
#include <cstdlib>
#include <string>

namespace hvr {

// Settings::item_fixes: "model:how" pairs separated by commas.
inline int item_fix(const std::string& fixes, int model) {
    const std::string key = std::to_string(model) + ":";
    size_t at = 0;
    while (at < fixes.size()) {
        size_t end = fixes.find(',', at);
        if (end == std::string::npos) end = fixes.size();
        if (fixes.compare(at, key.size(), key) == 0) return std::atoi(fixes.c_str() + at + key.size());
        at = end + 1;
    }
    return 0;
}

inline bool set_item_fix(std::string& fixes, int model, int how) {
    std::string kept;
    const std::string key = std::to_string(model) + ":";
    size_t at = 0;
    while (at < fixes.size()) {
        size_t end = fixes.find(',', at);
        if (end == std::string::npos) end = fixes.size();
        const std::string pair = fixes.substr(at, end - at);
        if (!pair.empty() && pair.compare(0, key.size(), key) != 0) kept += (kept.empty() ? "" : ",") + pair;
        at = end + 1;
    }
    if (how) kept += (kept.empty() ? "" : ",") + key + std::to_string(how);
    fixes = kept;
    return true;
}

// The number an item drawn from its own model goes by there: above any that
// Hytale's own drawing gives (a mesh's index count).
inline int item_fix_key(const std::string& id) {
    uint32_t hash = 2166136261u;
    for (const char c : id) hash = (hash ^ static_cast<uint8_t>(c)) * 16777619u;
    return static_cast<int>(1000000000u + hash % 1000000000u);
}

}  // namespace hvr
