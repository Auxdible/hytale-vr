// The models of the items in your hands, for drawing them ourselves: the
// plugin says which they are, their files come from Hytale's Assets.zip or,
// for a mod's items, from the plugin. Loads on a background thread.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "../core/held_item.h"

namespace hvr::items {

struct Loaded {
    held::HeldItem item;
    uint64_t serial = 0;  // different for each one loaded
    float fist_unit = 0;  // what it was settled for
};

// What's in a hand's slot: 0 the hotbar's item, 1 the off hand's. json is the
// plugin's description, "{}" for nothing.
void set_held(int slot, const std::string& json);
void forget();  // the plugin is gone

// "FILE <offset> <total> <base64> <path>": a piece of a file asked for.
void take_file(const std::string& line);
// The files to ask the plugin for next, each a line to send.
std::vector<std::string> take_requests();

enum class Ready { Nothing, Loading, Yes, Failed };
Ready state(int slot);
// The item in a slot, once loaded. fist_unit is the size of a unit of the
// drawn hand in item units.
std::shared_ptr<const Loaded> held(int slot, float fist_unit);

// An item that lies about rather than being in a hand, by its description:
// null until it's loaded, or if it can't be. Ask again each frame until it's there.
std::shared_ptr<const Loaded> loose(const std::string& json, float fist_unit);

}  // namespace hvr::items
