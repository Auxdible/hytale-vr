// The window size Hytale is told while VR runs, and where a point in the real
// window lies in it. Hytale's menus are laid out for a 16:9 screen; in a
// window of another shape (a maximized one loses its title bar's height) its
// buttons weren't where the laser pointed.
#pragma once

#include <algorithm>

namespace hvr {

struct WindowSize {
    int width = 0, height = 0;
};

// The smallest exact 16:9 size that covers the window. A 16:9 window keeps its own size.
inline WindowSize fit_16_9(int width, int height) {
    if (width <= 0 || height <= 0) return {width, height};
    const int k = std::max((width + 15) / 16, (height + 8) / 9);
    return {k * 16, k * 9};
}

// A coordinate along one side of a window, moved to a window of another size.
inline float map_point(float at, int from, int to) {
    return from > 0 && to > 0 ? at * static_cast<float>(to) / static_cast<float>(from) : at;
}

}  // namespace hvr
