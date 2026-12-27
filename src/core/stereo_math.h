// Platform-free math for rendering Hytale per eye: building each eye's
// matrices from Hytale's own camera block and the headset's eye frusta.
#pragma once

#include <cmath>

#include "controls.h"
#include "vrmath.h"

namespace hvr {

// General 4x4 inverse (Hytale's projections aren't rigid).
inline bool invert(const Mat4& a, Mat4& out) {
    const float* m = a.m;
    float inv[16];
    inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
    inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
    inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
    inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
    inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
    inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
    inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
    inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
    inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
    inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
    inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
    inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
    inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
    inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
    inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
    inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
    const float det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
    if (std::fabs(det) < 1e-20f) return false;
    for (int i = 0; i < 16; ++i) out.m[i] = inv[i] / det;
    return true;
}

inline Mat4 inverse(const Mat4& a) {
    Mat4 r;
    invert(a, r);
    return r;
}

// Whether a target could hold the whole picture at a smaller size: the same
// shape, give or take the rounding of its sides, down to a 32nd.
inline bool same_picture_shape(int w, int h, int whole_w, int whole_h) {
    if (w <= 0 || h <= 0 || whole_w <= 0 || whole_h <= 0 || w > whole_w || h > whole_h) return false;
    if (w < whole_w / 32 || h < whole_h / 32) return false;
    const float exact_w = static_cast<float>(h) * static_cast<float>(whole_w) / static_cast<float>(whole_h);
    const float exact_h = static_cast<float>(w) * static_cast<float>(whole_h) / static_cast<float>(whole_w);
    return std::fabs(static_cast<float>(w) - exact_w) <= 1.01f || std::fabs(static_cast<float>(h) - exact_h) <= 1.01f;
}

// True for a perspective matrix (as opposed to a 2D/fullscreen ortho one).
inline bool is_perspective(const Mat4& a) { return std::fabs(a.at(3, 2)) > 1e-4f || std::fabs(a.at(3, 0)) > 1e-4f || std::fabs(a.at(3, 1)) > 1e-4f; }

// An eye's projection: the headset's frustum sides with Hytale's depth rows,
// so depth stays exactly what Hytale's passes expect.
inline Mat4 eye_projection(const Mat4& headset, const Mat4& hytale) {
    Mat4 r = headset;
    for (int column = 0; column < 4; ++column) {
        r.at(2, column) = hytale.at(2, column);
        r.at(3, column) = hytale.at(3, column);
    }
    return r;
}

// Builds a GL projection from tangents of the frustum sides.
inline Mat4 projection_from_tangents(float left, float right, float bottom, float top, float near_z, float far_z) {
    Mat4 r;
    r.at(0, 0) = 2.0f / (right - left);
    r.at(0, 2) = (right + left) / (right - left);
    r.at(1, 1) = 2.0f / (top - bottom);
    r.at(1, 2) = (top + bottom) / (top - bottom);
    r.at(2, 2) = -(far_z + near_z) / (far_z - near_z);
    r.at(2, 3) = -2.0f * far_z * near_z / (far_z - near_z);
    r.at(3, 2) = -1.0f;
    r.at(3, 3) = 0.0f;
    return r;
}

// Hytale's ProjInfos: view-space xy = z * (uv * xy + zw), uv in 0..1.
inline void proj_infos(const Mat4& p, float out[4]) {
    out[0] = -2.0f / p.at(0, 0);
    out[1] = -2.0f / p.at(1, 1);
    out[2] = (1.0f - p.at(0, 2)) / p.at(0, 0);
    out[3] = (1.0f - p.at(1, 2)) / p.at(1, 1);
}

// Fullscreen passes get frustum rays as four "far corners", either in view
// space or in camera-relative world space. Each corner sits at some NDC xy
// and some distance; the eye's corner keeps both and changes the frustum.
struct CornerFit {
    bool ok = false;
    bool world_space = false;
};

inline float ndc_error(float value) {
    // Corners land on -1, 1 or 3 (oversized fullscreen triangles).
    const float candidates[3] = {-1.0f, 1.0f, 3.0f};
    float best = 1e9f;
    for (float c : candidates) best = std::fmin(best, std::fabs(value - c));
    return best;
}

inline bool view_corner_ndc(const Mat4& p, Vec3 c, float& x, float& y, float& distance) {
    if (c.z >= -1e-3f) return false;
    distance = -c.z;
    x = p.at(0, 0) * c.x / distance - p.at(0, 2);
    y = p.at(1, 1) * c.y / distance - p.at(1, 2);
    return true;
}

inline Vec3 view_corner(const Mat4& p, float x, float y, float distance) {
    return {distance * (x + p.at(0, 2)) / p.at(0, 0), distance * (y + p.at(1, 2)) / p.at(1, 1), -distance};
}

// Rewrites mono corners for an eye. view_* are rotation-only view matrices.
inline CornerFit eye_corners(const Vec3 mono[4], const Mat4& mono_p, const Mat4& mono_view, const Mat4& eye_p,
                             const Mat4& eye_view, Vec3 out[4]) {
    CornerFit fit;
    float err_view = 0, err_world = 0;
    float vx[4], vy[4], vd[4], wx[4], wy[4], wd[4];
    bool view_ok = true, world_ok = true;
    for (int i = 0; i < 4; ++i) {
        view_ok = view_ok && view_corner_ndc(mono_p, mono[i], vx[i], vy[i], vd[i]);
        if (view_ok) err_view += ndc_error(vx[i]) + ndc_error(vy[i]);
        const Vec3 as_view = transform_direction(mono_view, mono[i]);
        world_ok = world_ok && view_corner_ndc(mono_p, as_view, wx[i], wy[i], wd[i]);
        if (world_ok) err_world += ndc_error(wx[i]) + ndc_error(wy[i]);
    }
    if (!view_ok && !world_ok) return fit;
    fit.world_space = !view_ok || (world_ok && err_world < err_view);
    const float error = fit.world_space ? err_world : err_view;
    if (error > 0.2f) return fit;  // not a frustum we recognize; leave it
    const Mat4 eye_view_inverse = inverse_rigid(eye_view);
    for (int i = 0; i < 4; ++i) {
        if (fit.world_space) {
            out[i] = transform_direction(eye_view_inverse, view_corner(eye_p, wx[i], wy[i], wd[i]));
        } else {
            out[i] = view_corner(eye_p, vx[i], vy[i], vd[i]);
        }
    }
    fit.ok = true;
    return fit;
}

// Drives Hytale's camera toward the headset's direction with mouse motion,
// learning how far one mouse count turns the camera and how many frames later.
// Knowing both, it counts the motion still on its way: the camera can go all
// the way at once and never swings past what it's meant to look at.
struct MouseFollower {
    static constexpr int kLags = 5;  // frames from sending motion to seeing it, 1 to this many

    float gain_yaw = -0.0025f;    // radians per count, sign included (mouse right turns right)
    float gain_pitch = -0.0025f;  // radians per count (mouse down looks down)
    bool have_last = false;
    float pull = 0.3f;   // part of the gap closed per frame, once the camera's answer is known
    bool known = false;  // how the camera answers is clear
    int lag = 1;
    bool arrived = false;  // the motion sent before this step was enough to be on target

    static float wrap(float a) {
        const float pi = 3.14159265f;
        while (a > pi) a -= 2 * pi;
        while (a < -pi) a += 2 * pi;
        return a;
    }

    // Something else turned the camera (a teleport, a menu): start over from
    // where it is, but keep what was learned.
    void lose_track() { have_last = false; }

    // Engine and target angles in radians. Returns counts to send now.
    void step(float engine_yaw, float engine_pitch, float target_yaw, float target_pitch, int& out_x, int& out_y) {
        if (!have_last) {
            for (int i = 0; i <= kLags; ++i) x_[i] = y_[i] = 0, yaw_at_[i] = engine_yaw, pitch_at_[i] = engine_pitch;
            sent_yaw_ = engine_yaw;
            sent_pitch_ = engine_pitch;
            last_error_yaw_ = 0;
            tracked_ = 0;
        } else {
            ++tracked_;
            learn(wrap(engine_yaw - last_yaw_), engine_pitch - last_pitch_);
            // Where the camera is against where it should be by now. Its own
            // small moves (bobbing, a late frame) only count in part.
            const float off_yaw = wrap(engine_yaw - yaw_at_[lag - 1]) * 0.35f;
            const float off_pitch = (engine_pitch - pitch_at_[lag - 1]) * 0.35f;
            sent_yaw_ = wrap(sent_yaw_ + off_yaw);
            sent_pitch_ += off_pitch;
            for (int i = 0; i <= kLags; ++i) yaw_at_[i] = wrap(yaw_at_[i] + off_yaw), pitch_at_[i] += off_pitch;
        }
        last_yaw_ = engine_yaw;
        last_pitch_ = engine_pitch;
        have_last = true;

        // Right after losing track, motion may be on its way that isn't counted.
        const bool sure = known && tracked_ >= lag;
        float yaw_error = wrap(target_yaw - (sure ? sent_yaw_ : engine_yaw));
        float pitch_error = target_pitch - (sure ? sent_pitch_ : engine_pitch);
        // Near half a turn away, keep turning the way we were going instead
        // of flipping back and forth across the far side.
        const float pi = 3.14159265f;
        if (std::fabs(yaw_error) > 2.6f && last_error_yaw_ * yaw_error < 0)
            yaw_error += yaw_error > 0 ? -2 * pi : 2 * pi;
        last_error_yaw_ = yaw_error;
        arrived = sure && std::fabs(yaw_error) < 0.012f && std::fabs(pitch_error) < 0.012f;
        // Tiny errors are left alone, so the character doesn't jitter.
        const float deadband = 0.004f;  // about a quarter of a degree
        if (std::fabs(yaw_error) < deadband) yaw_error = 0;
        if (std::fabs(pitch_error) < deadband) pitch_error = 0;
        // Until the camera's answer is known, only part of the gap: too much
        // at once would overshoot and sway.
        const float part = sure ? pull : 0.3f;
        out_x = counts(part * yaw_error, gain_yaw);
        out_y = counts(part * pitch_error, gain_pitch);

        sent_yaw_ = wrap(sent_yaw_ + static_cast<float>(out_x) * gain_yaw);
        // Hytale's camera stops straight up and down.
        sent_pitch_ = std::fmax(-1.5708f, std::fmin(1.5708f, sent_pitch_ + static_cast<float>(out_y) * gain_pitch));
        for (int i = kLags; i > 0; --i) {
            x_[i] = x_[i - 1], y_[i] = y_[i - 1];
            yaw_at_[i] = yaw_at_[i - 1], pitch_at_[i] = pitch_at_[i - 1];
        }
        x_[0] = static_cast<float>(out_x), y_[0] = static_cast<float>(out_y);
        yaw_at_[0] = sent_yaw_, pitch_at_[0] = sent_pitch_;
    }

private:
    // What the camera did against what was sent, for each number of frames it
    // might be late. Older frames fade out.
    struct Fit {
        float counts2 = 0, both = 0, moved2 = 0;
        void add(float counts, float moved) {
            constexpr float kKeep = 0.97f;
            counts2 = counts2 * kKeep + counts * counts;
            both = both * kKeep + counts * moved;
            moved2 = moved2 * kKeep + moved * moved;
        }
        float gain() const { return counts2 > 0 ? both / counts2 : 0; }
        // How much of the camera's motion this explains, 0 to 1.
        float share() const { return counts2 > 0 && moved2 > 0 ? both * both / (counts2 * moved2) : 0; }
        // Whether enough was sent to tell, and it explains nearly all of it.
        bool clear() const {
            const float g = std::fabs(gain());
            return counts2 > 3000 && share() > 0.85f && g > 2e-5f && g < 0.05f;
        }
    };

    int counts(float angle, float gain) const {
        const float most = known ? std::fmin(1.5f / std::fabs(gain), 20000.0f) : 400.0f;
        return static_cast<int>(std::lround(std::fmax(-most, std::fmin(most, angle / gain))));
    }

    void learn(float moved_yaw, float moved_pitch) {
        // At its limit straight up or down, the camera doesn't answer.
        const bool free = std::fabs(last_pitch_) < 1.45f && std::fabs(last_pitch_ + moved_pitch) < 1.45f;
        int best = 0;
        float most = 0;
        for (int i = 0; i < kLags; ++i) {
            yaw_[i].add(x_[i], moved_yaw);
            if (free) pitch_[i].add(y_[i], moved_pitch);
            const float share = std::fmax(yaw_[i].clear() ? yaw_[i].share() : 0.0f,
                                          pitch_[i].clear() ? pitch_[i].share() : 0.0f);
            if (share > most) most = share, best = i;
        }
        if (most <= 0) return;  // nothing clear: keep what was learned before
        known = true;
        // Another number of frames only when it fits clearly better.
        const float now = std::fmax(yaw_[lag - 1].share(), pitch_[lag - 1].share());
        if (best != lag - 1 && most > now + 0.02f) lag = best + 1;
        if (yaw_[lag - 1].clear()) gain_yaw = yaw_[lag - 1].gain();
        if (pitch_[lag - 1].clear()) gain_pitch = pitch_[lag - 1].gain();
    }

    int tracked_ = 0;  // frames since it last lost track
    float last_yaw_ = 0, last_pitch_ = 0, last_error_yaw_ = 0;
    float sent_yaw_ = 0, sent_pitch_ = 0;  // where the camera ends up with all that was sent
    float x_[kLags + 1] = {}, y_[kLags + 1] = {};                 // counts sent, newest first
    float yaw_at_[kLags + 1] = {}, pitch_at_[kLags + 1] = {};     // and where they lead
    Fit yaw_[kLags], pitch_[kLags];
};

// Room-scale walking: when your head moves away from where your character
// stands, hold movement keys toward it until the character catches up.
struct RoomWalker {
    float start = 0.22f;  // world units of drift before walking
    float stop = 0.07f;   // close enough
    bool walking = false;

    // offset: head minus character, horizontal, in world units.
    // body_yaw: which way the character faces.
    MoveKeys step(Vec3 offset, float body_yaw) {
        offset.y = 0;
        const float distance = length(offset);
        if (!walking && distance > start) walking = true;
        if (walking && distance < stop) walking = false;
        MoveKeys keys;
        if (!walking) return keys;
        const Vec3 forward{-std::sin(body_yaw), 0, -std::cos(body_yaw)};
        const Vec3 right{std::cos(body_yaw), 0, -std::sin(body_yaw)};
        const float f = dot(offset, forward), r = dot(offset, right);
        const float threshold = 0.38f * distance;
        keys.forward = f > threshold;
        keys.back = f < -threshold;
        keys.right = r > threshold;
        keys.left = r < -threshold;
        return keys;
    }
};

// Yaw (around +Y, 0 = looking down -Z) and pitch of a forward vector.
inline float yaw_of(Vec3 forward) { return std::atan2(-forward.x, -forward.z); }
inline float pitch_of(Vec3 forward) {
    const float l = length(forward);
    return l > 1e-6f ? std::asin(std::fmax(-1.0f, std::fmin(1.0f, forward.y / l))) : 0.0f;
}

// Hytale carries last frame's depth over to this frame with `reproject`, from its
// camera's view then to its picture now. That depth is really an eye's: this
// takes it from the eye's view instead. Views are last frame's.
inline Mat4 reproject_from_eye(const Mat4& reproject, const Mat4& camera_view, const Mat4& eye_view) {
    return reproject * camera_view * inverse_rigid(eye_view);
}

}  // namespace hvr
