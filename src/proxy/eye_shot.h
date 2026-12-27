// Saves what each eye sees as pictures in the logs folder, with the shading
// buffer behind it (corner shading, depth and shadow per pixel) and where the
// eyes were, to find things that only look wrong in the headset. Render thread
// only, at the end of a frame; the caller saves and restores GL state.
#pragma once

#include "gl_api.h"

namespace hvr::eye_shot {

// From the menu: saves once the menu has been closed for a moment. Any thread.
void request();
bool pending();
// Once per frame in the world, after the eyes are finished. Also saves twice by
// itself per run of the game: 45 seconds in and 4 minutes in.
void step(const GLuint eye_fbo[2], int width, int height, bool menu_open);

}  // namespace hvr::eye_shot
