// Hytale draws only what its own camera faces. These work out how much of your
// view that covers, how far the camera can turn before you'd see the edge, and
// where a spot in one picture was in another. Rotation only: things right by
// your face shift a little. Platform-free.
#pragma once

#include "stereo_math.h"

namespace hvr {

// Takes (x, y, 1, 0), a spot in the picture from one camera (-1 to 1 each way),
// to (x, y, ?, w) in the picture from another. Views are world to camera.
inline Mat4 between_pictures(const Mat4& to_projection, const Mat4& to_view, const Mat4& from_projection,
                             const Mat4& from_view) {
    const Mat4& f = from_projection;
    const Vec3 columns[3] = {{1 / f.at(0, 0), 0, 0},
                             {0, 1 / f.at(1, 1), 0},
                             {f.at(0, 2) / f.at(0, 0), f.at(1, 2) / f.at(1, 1), -1}};
    const Mat4 back = inverse_rigid(from_view);
    Mat4 r;
    for (int c = 0; c < 3; ++c) {
        const Vec3 v = transform_direction(to_view, transform_direction(back, columns[c]));
        const Vec3 on = transform_direction(to_projection, v);
        r.at(0, c) = on.x;
        r.at(1, c) = on.y;
        r.at(2, c) = 0;
        r.at(3, c) = -v.z;
    }
    for (int row = 0; row < 4; ++row) r.at(row, 3) = 0;
    return r;
}

// How far past the other picture's edge a spot is: 0 on the edge, negative inside.
inline float past_edge(const Mat4& between, float x, float y) {
    const auto row = [&](int r) { return between.at(r, 0) * x + between.at(r, 1) * y + between.at(r, 2); };
    const float w = row(3);
    if (w < 1e-3f) return 1000;
    return std::fmax(std::fabs(row(0)), std::fabs(row(1))) / w - 1;
}

// The most any of what you see is past the edge of Hytale's picture. The lenses
// show about a round part of each eye's picture, not its corners.
inline float view_past_edge(const Mat4& camera_projection, const Mat4& camera_view, const Mat4 eye_projection[2],
                            const Mat4 eye_view[2]) {
    float most = -1;
    for (int e = 0; e < 2; ++e) {
        const Mat4 between = between_pictures(camera_projection, camera_view, eye_projection[e], eye_view[e]);
        for (int i = 0; i < 16; ++i) {
            const float a = 6.2831853f * static_cast<float>(i) / 16;
            most = std::fmax(most, past_edge(between, 0.95f * std::cos(a), 0.95f * std::sin(a)));
        }
    }
    return most;
}

// The view of a camera that looks along a direction, held level like Hytale's.
inline Mat4 level_view(Vec3 forward) {
    return inverse_rigid(rotation_y(yaw_of(forward)) * rotation_x(pitch_of(forward)));
}

// Part of the way from gaze to target, at most `limit` radians, that keeps all
// you see in Hytale's picture. At least a few degrees, also when your view
// doesn't fit to begin with (your head tilted sideways).
inline Vec3 turn_within_view(Vec3 gaze, Vec3 target, float limit, const Mat4& camera_projection,
                             const Mat4 eye_projection[2], const Mat4 eye_view[2]) {
    constexpr float kLeast = 0.09f;  // about 5 degrees
    gaze = normalize(gaze);
    target = normalize(target);
    const float cosine = std::fmax(-1.0f, std::fmin(1.0f, dot(gaze, target)));
    const float whole = std::acos(cosine);
    const Vec3 side = target - gaze * cosine;
    if (whole <= kLeast || length(side) < 1e-4f) return whole <= kLeast ? target : gaze;
    const Vec3 across = normalize(side);
    const auto turned = [&](float angle) { return normalize(gaze * std::cos(angle) + across * std::sin(angle)); };
    const auto fits = [&](float angle) {
        return view_past_edge(camera_projection, level_view(turned(angle)), eye_projection, eye_view) <= -0.02f;
    };
    float high = std::fmin(whole, limit);
    if (high <= kLeast || fits(high)) return turned(high);
    float low = kLeast;
    for (int i = 0; i < 7; ++i) {
        const float middle = (low + high) * 0.5f;
        (fits(middle) ? low : high) = middle;
    }
    return turned(low);
}

}  // namespace hvr
