// Has Hytale draw what's where you look, not what its camera faces: while you
// attack that camera is turned to your hand's target. Hytale works out the six
// sides of what a camera sees in one small function; this stands in for it and
// answers for your head's direction when it's asked about the main camera.
// When the function isn't found (a Hytale update), nothing changes.
#pragma once

#include "../core/vrmath.h"

namespace hvr::gaze_cull {

// Finds the function and stands in for it, once.
void install();
bool installed();

// Once per frame, before Hytale's next: where the head points (its axes to
// Hytale's world) and the main camera's projection. Off leaves Hytale alone.
void set(bool on, const Mat4& head, const Mat4& camera_projection);

// How many cameras were answered for your head since the last call.
int take_turned();

}  // namespace hvr::gaze_cull
