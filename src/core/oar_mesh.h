// The oars drawn in your hands, made from those of Hytale's own boat model:
// longer on both sides, so their handles come up in front of you and their
// blades reach the water. Platform-free.
#pragma once

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "blocky_model.h"
#include "rowing.h"
#include "vrmath.h"

namespace hvr {

// How an oar's mesh sits in the boat (blocks): x out over the side in line
// with the handle, y up, from the lock.
inline Mat4 oar_frame(const Oar& oar, int side) {
    const Vec3 x = oar.inward(side) * -1.0f;
    const Vec3 z = normalize(cross(x, {0, 1, 0}));
    const Vec3 y = cross(z, x), at = Oar::lock(side);
    Mat4 m;
    const Vec3 columns[4] = {x, y, z, at};
    for (int c = 0; c < 4; ++c) m.at(0, c) = columns[c].x, m.at(1, c) = columns[c].y, m.at(2, c) = columns[c].z;
    return m;
}

// One oar's mesh, in the axes above. False when the model has no such parts.
inline bool build_oar(const blocky::Model& model, int side, int width, int height, std::vector<blocky::Vertex>& out) {
    constexpr float kUnits = 32;  // a block, at a boat's size
    constexpr float kThinner = 0.5f;
    const std::string name = side == 0 ? "Oar_L" : "Oar_R";
    const int lock = model.find((name + "_Control").c_str()), root = model.find(name.c_str());
    if (lock < 0 || root < 0) return false;
    const blocky::Pose rest(model.parts.size());
    const std::vector<Mat4> frames = blocky::part_frames(model, rest);
    // The shaft is the longest part; it says which way the oar runs.
    int shaft = -1;
    for (size_t i = 0; i < model.parts.size(); ++i) {
        const blocky::Part& part = model.parts[i];
        if (part.shape != blocky::Part::Shape::Box || !model.under(static_cast<int>(i), root)) continue;
        if (shaft < 0 || part.size.x > model.parts[static_cast<size_t>(shaft)].size.x) shaft = static_cast<int>(i);
    }
    if (shaft < 0 || model.parts[static_cast<size_t>(shaft)].size.x < 10) return false;
    const Mat4 to_shaft = inverse_rigid(frames[static_cast<size_t>(shaft)]);
    const Vec3 hinge = transform_point(to_shaft, position_of(frames[static_cast<size_t>(lock)]));
    const Vec3 offset = model.parts[static_cast<size_t>(shaft)].offset;

    struct Piece {
        std::vector<blocky::Vertex> mesh;
        bool shaft;
    };
    std::vector<Piece> pieces;
    float low = 1e9f, high = -1e9f;
    for (size_t i = 0; i < model.parts.size(); ++i) {
        if (!model.under(static_cast<int>(i), root)) continue;
        blocky::Pose only(model.parts.size());
        for (size_t k = 0; k < only.size(); ++k) only[k].visible = k == i ? -1 : 0;
        Piece piece;
        piece.shaft = static_cast<int>(i) == shaft;
        blocky::build(model, only, frames, to_shaft, width, height, piece.mesh);
        if (piece.mesh.empty()) continue;
        for (const blocky::Vertex& v : piece.mesh) low = std::fmin(low, v.x), high = std::fmax(high, v.x);
        pieces.push_back(std::move(piece));
    }
    if (pieces.empty()) return false;
    // The blade's end is further from the lock than the handle's.
    const float outward = high - hinge.x > hinge.x - low ? 1.0f : -1.0f;
    const float tip = (outward > 0 ? high - hinge.x : hinge.x - low) / kUnits;
    const float end = (outward > 0 ? hinge.x - low : high - hinge.x) / kUnits;
    const float cosine = std::cos(Oar::kDroop), sine = std::sin(Oar::kDroop);
    out.clear();
    for (const Piece& piece : pieces) {
        // The shaft bends at the lock, so there are two of it.
        for (int half = 0; half < (piece.shaft ? 2 : 1); ++half) {
            for (blocky::Vertex v : piece.mesh) {
                float x = (v.x - hinge.x) * outward / kUnits;
                // A blade stands on its edge in the water.
                const float y = (v.z - offset.z) / kUnits, z = (v.y - offset.y) * -outward / kUnits;
                bool inboard = x < 0;
                if (piece.shaft) {
                    if (inboard != (half == 0)) x = 0;
                    inboard = half == 0;
                }
                if (inboard) x = x < 0 ? x - (Oar::kHandleEnd - end) : 0;
                else x = x > 0 ? x + (Oar::kBlade - tip) : 0;
                // The model's handles are as thick as a leg.
                v.x = inboard ? x : x * cosine + y * sine;
                v.y = inboard ? y * kThinner : y * cosine - x * sine;
                v.z = inboard ? z * kThinner : z;
                out.push_back(v);
            }
        }
    }
    return true;
}

}  // namespace hvr
