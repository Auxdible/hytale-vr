// What's in Hytale's utility slots, the ones for your other hand, as the server
// plugin tells it: "OFFHAND <slot out, -1 none> <1 if it shows beside what you
// hold> <name>|<name>|...", with nothing for an empty slot. Platform-free.
#pragma once

#include <cstdlib>
#include <string>
#include <vector>

namespace hvr {

struct OffhandSlots {
    int active = -1;
    bool shows = true;               // false with a bow or a pickaxe, which take both hands
    std::vector<std::string> names;  // empty before the plugin has said
    bool known() const { return !names.empty(); }
    bool any() const {
        for (const std::string& name : names)
            if (!name.empty()) return true;
        return false;
    }
};

inline bool parse_offhand(const std::string& line, OffhandSlots& out) {
    if (line.rfind("OFFHAND ", 0) != 0) return false;
    const char* at = line.c_str() + 8;
    char* end = nullptr;
    OffhandSlots slots;
    slots.active = static_cast<int>(std::strtol(at, &end, 10));
    if (end == at || *end != ' ') return false;
    at = end + 1;
    if ((*at != '0' && *at != '1') || at[1] != ' ') return false;
    slots.shows = *at == '1';
    const std::string names = at + 2;
    for (size_t from = 0;;) {
        const size_t bar = names.find('|', from);
        slots.names.push_back(names.substr(from, bar == std::string::npos ? bar : bar - from));
        if (bar == std::string::npos) break;
        from = bar + 1;
    }
    if (slots.active < -1 || slots.active >= static_cast<int>(slots.names.size())) slots.active = -1;
    out = slots;
    return true;
}

// The slot after the one that's out: the next with something in it, and after
// the last one none (-1), which puts the item away.
inline int next_offhand(const OffhandSlots& slots) {
    for (int i = slots.active + 1; i < static_cast<int>(slots.names.size()); ++i)
        if (!slots.names[i].empty()) return i;
    return -1;
}

// A name on two lines where it's long, for a slice of the radial menu.
inline std::string two_lines(std::string name) {
    if (name.size() <= 9) return name;
    size_t best = std::string::npos;
    const auto off = [&](size_t at) { return at > name.size() / 2 ? at - name.size() / 2 : name.size() / 2 - at; };
    for (size_t at = name.find(' '); at != std::string::npos; at = name.find(' ', at + 1))
        if (best == std::string::npos || off(at) < off(best)) best = at;
    if (best != std::string::npos) name[best] = '\n';
    return name;
}

}  // namespace hvr
