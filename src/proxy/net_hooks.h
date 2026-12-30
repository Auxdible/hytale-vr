#pragma once

#include "core/game_link.h"

namespace hvr::net {

// Listens in on Hytale's network library, for playing in someone else's world.
// Call it once, before Hytale connects to anything.
void install();
// Never null; it links by itself once a server has the plugin.
GameLink& link();

}  // namespace hvr::net
