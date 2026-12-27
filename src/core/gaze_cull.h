// Hytale draws what's inside its camera's view. In VR that camera turns to what
// your hand attacks while you look elsewhere. These move the view it draws to
// where your head points, seen from the same spot. Platform-free.
#pragma once

#include <cmath>

#include "vrmath.h"

namespace hvr {

// What of a camera's combined view and projection matrix says about it.
struct CameraFacing {
    bool ok = false;  // a perspective camera
    double right[3], up[3], forward[3], position[3];
    double scale_x = 0, scale_y = 0;  // the projection's: one over the tangents of half its view
};

inline CameraFacing camera_facing(const Mat4& m) {
    CameraFacing r;
    double row[4][4];
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) row[i][j] = m.at(i, j);
    const auto dot3 = [](const double* a, const double* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    // Its last row is how far ahead something is.
    const double ahead = std::sqrt(dot3(row[3], row[3]));
    if (!(std::fabs(ahead - 1) < 0.01)) return r;
    for (int i = 0; i < 3; ++i) r.forward[i] = row[3][i] / ahead;
    const auto side = [&](const double* from, double* out, double& scale) {
        const double along = dot3(from, r.forward);
        for (int i = 0; i < 3; ++i) out[i] = from[i] - along * r.forward[i];
        scale = std::sqrt(dot3(out, out));
        if (scale > 1e-6)
            for (int i = 0; i < 3; ++i) out[i] /= scale;
    };
    side(row[0], r.right, r.scale_x);
    side(row[1], r.up, r.scale_y);
    if (r.scale_x < 0.05 || r.scale_y < 0.05 || std::fabs(dot3(r.right, r.up)) > 0.01) return r;
    // The one spot all three rows call zero.
    const double *a = row[0], *b = row[1], *c = row[3];
    const auto cross3 = [](const double* p, const double* q, double* out) {
        out[0] = p[1] * q[2] - p[2] * q[1], out[1] = p[2] * q[0] - p[0] * q[2], out[2] = p[0] * q[1] - p[1] * q[0];
    };
    double bc[3], ca[3], ab[3];
    cross3(b, c, bc), cross3(c, a, ca), cross3(a, b, ab);
    const double whole = dot3(a, bc);
    if (std::fabs(whole) < 1e-9) return r;
    for (int i = 0; i < 3; ++i) r.position[i] = -(a[3] * bc[i] + b[3] * ca[i] + c[3] * ab[i]) / whole;
    r.ok = true;
    return r;
}

// The same camera at the same spot, facing the way the head does instead. head
// takes the head's axes to the world's (its position doesn't matter).
inline Mat4 face_like_head(const Mat4& m, const CameraFacing& facing, const Mat4& head) {
    // First the world is turned so what's ahead of the head is ahead of the camera.
    double turn[3][3];
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            turn[i][j] = facing.right[i] * head.at(j, 0) + facing.up[i] * head.at(j, 1) - facing.forward[i] * head.at(j, 2);
    double shift[3];
    for (int i = 0; i < 3; ++i)
        shift[i] = facing.position[i] - (turn[i][0] * facing.position[0] + turn[i][1] * facing.position[1] +
                                         turn[i][2] * facing.position[2]);
    Mat4 out;
    for (int i = 0; i < 4; ++i) {
        for (int j = 0; j < 3; ++j)
            out.at(i, j) = static_cast<float>(m.at(i, 0) * turn[0][j] + m.at(i, 1) * turn[1][j] + m.at(i, 2) * turn[2][j]);
        out.at(i, 3) = static_cast<float>(m.at(i, 0) * shift[0] + m.at(i, 1) * shift[1] + m.at(i, 2) * shift[2] + m.at(i, 3));
    }
    return out;
}

// The six sides of what a camera sees, in Hytale's order: near, far, left,
// right, top, bottom. Each points outward, as
// Hytale has them: x, y, z and the distance.
inline void view_sides(const Mat4& m, float sides[6][4]) {
    constexpr int kRow[6] = {2, 2, 0, 0, 1, 1};
    constexpr float kSign[6] = {1, -1, 1, -1, -1, 1};
    for (int i = 0; i < 6; ++i) {
        float side[4];
        for (int j = 0; j < 4; ++j) side[j] = m.at(3, j) + kSign[i] * m.at(kRow[i], j);
        const float one = -1.0f / std::sqrt(side[0] * side[0] + side[1] * side[1] + side[2] * side[2]);
        for (int j = 0; j < 4; ++j) sides[i][j] = side[j] * one;
    }
}

}  // namespace hvr
