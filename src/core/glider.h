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
    };

    static constexpr float kDegree = 0.01745329f;
    // Banking: a little unevenness is just how you hold your arms.
    static constexpr float kBankStart = 10 * kDegree, kBankFull = 35 * kDegree;
    static constexpr float kDiveAt = 22 * kDegree, kDiveUntil = 12 * kDegree;
    static constexpr float kBrakeAt = 28 * kDegree, kBrakeUntil = 16 * kDegree;
    // How you hold the bars while you settle in after opening it is level.
    static constexpr float kSettle = 2.0f;

    // left, right: your palms. left_way, right_way: where your hands point.
    // gaze: where you look. All in one space with y up.
    Out step(Vec3 left, Vec3 right, Vec3 left_way, Vec3 right_way, Vec3 gaze, float dt) {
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

        const Vec3 way = left_way + right_way;
        const float tip = length(way) > 0.5f ? std::asin(std::clamp(normalize(way).y, -1.0f, 1.0f)) : level_ + out_.nose;
        if (!started_) level_ = tip;
        started_ = true;
        time_ += dt;
        if (time_ < kSettle) level_ += (tip - level_) * std::fmin(1.0f, 2.0f * dt);
        level_ = std::clamp(level_, -20 * kDegree, 50 * kDegree);
        out_.nose += (tip - level_ - out_.nose) * std::fmin(1.0f, 10.0f * dt);
        const bool settled = time_ > 0.5f;
        out_.dive = settled && -out_.nose > (out_.dive ? kDiveUntil : kDiveAt);
        out_.brake = settled && out_.nose > (out_.brake ? kBrakeUntil : kBrakeAt);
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
    float time_ = 0, level_ = 0;
};

}  // namespace hvr
