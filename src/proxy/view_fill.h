// While Hytale's camera is turned to what your hand attacks or uses, Hytale
// leaves out what's outside that camera's view, though your head still looks at
// it. This keeps each eye's last whole picture and shows it there, turned to
// where you look now, until the camera is back. Render thread only, at the end
// of a frame; the caller saves and restores GL state.
#pragma once

#include "../core/view_cover.h"
#include "gl_api.h"

namespace hvr::view_fill {

struct Frame {
    int number = 0;
    int width = 0, height = 0;
    GLuint fbo[2] = {};  // each eye's finished picture
    Mat4 eye_projection[2], eye_view[2];
    Mat4 camera_projection, camera_view;  // Hytale's
    Vec3 camera;                          // where it is in the world
    float turned = 0;                     // radians between it and your gaze
};
// Keeps the frame's pictures, or fills in what they lack. True when it filled.
bool step(const Frame& frame);

}  // namespace hvr::view_fill
