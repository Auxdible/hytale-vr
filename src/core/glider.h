// Flying a glider with your body: it goes the way you hold it, turns when you
// bank it, and dives or slows down when you tip its nose. Platform-free.
#pragma once

#include <algorithm>
#include <cmath>

#include "controls.h"
#include "vrmath.h"

namespace hvr {

// Hytale only flies along or between its four movement keys. Switching between
// the two directions around the wanted one averages out to it, which the
// glider's slow steering makes smooth.
struct KeyBlend {
    static constexpr float kHold = 0.05f;  // seconds a choice stays

    // turn: how far to the left of Hytale's camera to go, radians.
    MoveKeys step(float turn, float dt) {
        float x, y;
        rotate_stick(0, 1, turn, x, y);
        behind_x_ += (x - at_x_) * dt, behind_y_ += (y - at_y_) * dt;
        const float most = 2 * kHold, behind = std::sqrt(behind_x_ * behind_x_ + behind_y_ * behind_y_);
        if (behind > most) behind_x_ *= most / behind, behind_y_ *= most / behind;
        if ((held_ -= dt) > 0) return keys_;
        held_ = kHold;
        float best = -10;
        for (int i = 0; i < 8; ++i) {
            const float angle = static_cast<float>(i) * 0.78539816f;
            const float dx = std::sin(angle), dy = std::cos(angle);
            const float fits = dx * (x + behind_x_ / kHold) + dy * (y + behind_y_ / kHold);
            if (fits <= best) continue;
            best = fits, at_x_ = dx, at_y_ = dy;
        }
        keys_ = stick_to_keys(at_x_, at_y_, 0.1f);
        return keys_;
    }

private:
    MoveKeys keys_;
    float at_x_ = 0, at_y_ = 1, behind_x_ = 0, behind_y_ = 0, held_ = 0;
};

struct GliderSteer {
    struct Out {
        Vec3 ahead{0, 0, -1};  // the way to fly, level, in the space of the hands
        float turn = 0;        // -1..1, positive to the right
        bool dive = false, brake = false;
        float nose = 0;        // how far the nose is tipped up, radians
        float hands = 0;       // how far up your hands point, radians; past straight up is over 90 degrees
    };

    static constexpr float kDegree = 0.01745329f;
    // Banking: a little unevenness is just how you hold your arms.
    static constexpr float kBankStart = 10 * kDegree, kBankFull = 35 * kDegree;
    // How far your hands point up in a relaxed hold, elbows bent: that flies
    // level. Fixed rather than taken from how you open the glider, which is
    // often with your hands out ahead, and those are to dive.
    static constexpr float kLevel = 35;  // degrees
    // From there: down to pointing about straight ahead dives, and only a
    // clear pull back, to nearly upright, slows down.
    static constexpr float kDiveAt = 25 * kDegree, kDiveUntil = 17 * kDegree;
    static constexpr float kBrakeAt = 35 * kDegree, kBrakeUntil = 25 * kDegree;
    // This much either way still shows the glider level.
    static constexpr float kNoseRest = 10 * kDegree;
    // Time to take hold after opening it, before tipping counts.
    static constexpr float kSettle = 1.0f;

    // left, right: your palms. left_way, right_way: where your hands point.
    // gaze: where you look. All in one space with y up. level_degrees: how far
    // up your hands point when you fly level.
    Out step(Vec3 left, Vec3 right, Vec3 left_way, Vec3 right_way, Vec3 gaze, float dt,
             float level_degrees = kLevel) {
        const Vec3 between = right - left;
        const float level = std::sqrt(between.x * between.x + between.z * between.z);
        gaze.y = 0;
        gaze = length(gaze) > 1e-3f ? normalize(gaze) : out_.ahead;
        // Hands together or crossed say nothing about where the glider faces.
        const Vec3 facing = level > 1e-3f ? Vec3{between.z / level, 0, -between.x / level} : gaze;
        const bool held = level > 0.15f && dot(facing, gaze) > 0;
        const Vec3 want = held ? facing : gaze;
        const float follow = std::fmin(1.0f, 6.0f * dt);
        out_.ahead = started_ ? normalize(out_.ahead + (want - out_.ahead) * follow) : want;

        const float bank = held ? std::atan2(-between.y, level) : 0;
        const float turn =
            std::clamp((std::fabs(bank) - kBankStart) / (kBankFull - kBankStart), 0.0f, 1.0f) * (bank < 0 ? -1.0f : 1.0f);
        out_.turn += (turn - out_.turn) * std::fmin(1.0f, 8.0f * dt);

        Vec3 way = left_way + right_way;
        if (length(way) > 0.5f) {
            way = normalize(way);
            float tip = std::asin(std::clamp(way.y, -1.0f, 1.0f));
            // Pulled back past straight up is further up, not on its way down.
            if (way.y > 0.5f && way.x * want.x + way.z * want.z < 0) tip = 3.14159265f - tip;
            out_.hands = started_ ? out_.hands + (tip - out_.hands) * std::fmin(1.0f, 10.0f * dt) : tip;
        } else if (!started_) {
            out_.hands = level_degrees * kDegree;
        }
        started_ = true;
        time_ += dt;
        const float tipped = out_.hands - level_degrees * kDegree;
        out_.nose = tipped - std::clamp(tipped, -kNoseRest, kNoseRest);
        const bool settled = time_ > kSettle;
        out_.dive = settled && -tipped > (out_.dive ? kDiveUntil : kDiveAt);
        out_.brake = settled && tipped > (out_.brake ? kBrakeUntil : kBrakeAt);
        return out_;
    }

    // A hand out of sight: straight on, level.
    Out lost() {
        out_.turn = 0;
        out_.dive = out_.brake = false;
        return out_;
    }

private:
    Out out_;
    bool started_ = false;
    float time_ = 0;
};

}  // namespace hvr
