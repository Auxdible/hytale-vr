// Moves, zooms and centers Hytale's map with the controllers. Hytale only knows
// a mouse there, so a push on the stick becomes drags with it. Platform-free.
#pragma once

#include <algorithm>
#include <cmath>

#include "stereo_math.h"
#include "vrmath.h"

namespace hvr {

// How far (in views, right and down) the map has to be dragged for a spot, in
// chunks, to come to the middle. chunks_to_clip is what Hytale draws it with.
inline void map_offset(const Mat4& chunks_to_clip, float chunk_x, float chunk_z, float& right, float& down) {
    const Mat4& m = chunks_to_clip;
    const float w = m.at(3, 0) * chunk_x + m.at(3, 1) * chunk_z + m.at(3, 3);
    const float k = std::fabs(w) > 1e-6f ? 0.5f / w : 0.5f;
    right = -(m.at(0, 0) * chunk_x + m.at(0, 1) * chunk_z + m.at(0, 3)) * k;
    down = (m.at(1, 0) * chunk_x + m.at(1, 1) * chunk_z + m.at(1, 3)) * k;
}

struct MapControls {
    struct In {
        bool main_trigger = false, other_trigger = false;  // the pointing hand's, and the one with the map
        bool center = false, marker = false;               // pressed just now
        bool hovering = false;                             // the laser is on the map
        float move_x = 0, move_y = 0;                      // the stick past its dead zone, -1..1, up is +1
        float zoom = 0;                                    // likewise; +1 zooms in
        float hands_apart = 0;                             // meters
        bool offset_known = false;                         // where you are, as map_offset says
        float right = 0, down = 0;
    };
    struct Out {
        bool cursor = false;  // the mouse goes to u, v and not where the laser points
        float u = 0.5f, v = 0.5f;
        bool left = false, right = false, middle = false;
        int wheel = 0;        // clicks, positive zooms in
        bool centered = false, lost = false;  // just got there, or gave up
    };

    bool centering() const { return centering_; }

    Out step(const In& in, float dt) {
        Out out;
        zoom(in, dt, out);
        clicks(in, out);
        drag(in, dt, out);
        return out;
    }

private:
    // Moving the mouse, pressing and letting go reach Hytale by different ways,
    // so there are a few frames between them.
    static constexpr int kSettle = 2;
    static constexpr float kSpeed = 0.9f;       // views a second with the stick all the way
    static constexpr float kPinchStep = 0.14f;  // of the hands' distance (as a logarithm), per click
    enum class Drag { None, Aim, Press, Move, Hold, Release };

    void zoom(const In& in, float dt, Out& out) {
        int clicks = 0;
        const bool both = in.main_trigger && in.other_trigger && in.hands_apart > 0.02f;
        if (both && !pinching_) {
            pinching_ = both_used_ = true;
            pinch_from_ = in.hands_apart;
        }
        if (!both) pinching_ = false;
        if (!in.main_trigger && !in.other_trigger) both_used_ = false;
        if (pinching_) {
            const float moved = std::log(in.hands_apart / pinch_from_) / kPinchStep;
            clicks = static_cast<int>(moved);
            if (clicks) pinch_from_ *= std::exp(kPinchStep * static_cast<float>(clicks));
        }
        if (in.zoom == 0) scroll_ = 0;
        scroll_ += in.zoom * 10.0f * dt;
        const int turned = static_cast<int>(scroll_);
        scroll_ -= static_cast<float>(turned);
        clicks += turned;
        if (clicks || in.zoom != 0 || pinching_) zoomed_for_ = 12;
        else zoomed_for_ = std::max(0, zoomed_for_ - 1);
        if (zoomed_for_ && centering_) stop();
        waiting_ += clicks;
        if (!zoomed_for_) waiting_ = 0;
        if (!zoomed_for_ || drag_ != Drag::None || in.hovering) aimed_for_ = 0;
        else ++aimed_for_, out.cursor = true;  // off the map the wheel would go to whatever the mouse was left on
        if (drag_ == Drag::None && (in.hovering || aimed_for_ > kSettle)) {
            out.wheel = waiting_;
            waiting_ = 0;
        }
    }

    void clicks(const In& in, Out& out) {
        // The map can't be dragged and zoomed at once: the button comes up
        // while it zooms, and takes hold again after.
        holding_ = in.main_trigger && (holding_ || in.hovering);
        out.left = holding_ && !both_used_ && !zoomed_for_ && drag_ == Drag::None;
        // The other trigger clicks as it's let go, since it may be the first of both.
        if (other_was_ && !in.other_trigger && !both_was_ && in.hovering && drag_ == Drag::None) right_frames_ = 3;
        other_was_ = in.other_trigger;
        both_was_ = both_used_;
        out.right = right_frames_ > 0;
        right_frames_ = std::max(0, right_frames_ - 1);
        if (in.marker && in.hovering && drag_ == Drag::None) middle_frames_ = 3;
        out.middle = middle_frames_ > 0;
        middle_frames_ = std::max(0, middle_frames_ - 1);
    }

    void stop() {
        centering_ = false;
        if (drag_ == Drag::Aim) drag_ = Drag::None;
        else if (drag_ == Drag::Press || drag_ == Drag::Move) next(Drag::Hold);
    }

    void next(Drag drag) {
        drag_ = drag;
        frames_ = 0;
    }

    void drag(const In& in, float dt, Out& out) {
        const bool pushed = in.move_x != 0 || in.move_y != 0;
        if (centering_ && (pushed || in.main_trigger || in.other_trigger)) stop();
        if (in.center && in.offset_known && !centering_ && !in.main_trigger) {
            centering_ = true;
            strokes_ = 0;
            last_ = 1e9f;
        }
        // Where the map goes: against the stick, or to bring you to the middle.
        float x = -in.move_x * kSpeed * dt, y = in.move_y * kSpeed * dt;
        if (drag_ == Drag::None) {
            // Hytale takes a moment to draw where it went.
            if (++rest_ < (centering_ && strokes_ ? 8 : 1) || in.main_trigger || zoomed_for_ || out.right || out.middle) return;
            if (centering_) {
                if (!in.offset_known) return give_up(out);
                const float left = std::hypot(in.right, in.down);
                if (left < 0.02f) {
                    centering_ = false;
                    out.centered = true;
                    return;
                }
                // Some pictures are upside down in their textures: if you went
                // the wrong way up or down, so is this one.
                if (strokes_ == 1 && std::fabs(aim_y_) > 0.02f && std::fabs(in.down) > std::fabs(aim_y_) + 0.01f) flip_ = -flip_;
                else if (strokes_ > 1 && left > last_ - 0.005f) return give_up(out);
                if (++strokes_ > 30) return give_up(out);
                last_ = left;
                aim_y_ = in.down;
                x = goal_x_ = in.right;
                y = goal_y_ = in.down * flip_;
            } else if (!pushed) {
                return;
            }
            // From the side it comes from, for a long pull, clear of the lists
            // at the edges.
            const float size = std::max(std::max(std::fabs(x), std::fabs(y)), 1e-6f);
            u_ = 0.5f - 0.3f * x / size;
            v_ = 0.5f - 0.3f * y / size;
            if (centering_) {
                // As far as fits, straight there.
                float fits = 1;
                if (goal_x_ != 0) fits = std::min(fits, ((goal_x_ > 0 ? 0.96f : 0.04f) - u_) / goal_x_);
                if (goal_y_ != 0) fits = std::min(fits, ((goal_y_ > 0 ? 0.96f : 0.04f) - v_) / goal_y_);
                goal_x_ = u_ + goal_x_ * fits;
                goal_y_ = v_ + goal_y_ * fits;
            }
            next(Drag::Aim);
        }
        ++frames_;
        switch (drag_) {
            case Drag::Aim:
                if (frames_ > kSettle) next(Drag::Press);
                break;
            case Drag::Press:
                if (frames_ > kSettle) next(Drag::Move);
                break;
            case Drag::Move:
                if (centering_) {
                    const float dx = goal_x_ - u_, dy = goal_y_ - v_, left = std::hypot(dx, dy);
                    const float go = std::min(left, 2.5f * dt);
                    if (left > 1e-5f) u_ += dx / left * go, v_ += dy / left * go;
                    if (left - go < 1e-4f) next(Drag::Hold);
                } else {
                    u_ += x, v_ += y;
                    if (!pushed || in.main_trigger || zoomed_for_ || u_ < 0.04f || u_ > 0.96f || v_ < 0.04f || v_ > 0.96f)
                        next(Drag::Hold);
                    u_ = std::clamp(u_, 0.04f, 0.96f);
                    v_ = std::clamp(v_, 0.04f, 0.96f);
                }
                break;
            case Drag::Hold:
                if (frames_ >= kSettle) next(Drag::Release);
                break;
            case Drag::Release:
                if (frames_ >= kSettle) next(Drag::None), rest_ = 0;
                break;
            default: break;
        }
        out.left = drag_ == Drag::Press || drag_ == Drag::Move || drag_ == Drag::Hold;
        out.cursor = true;
        out.u = u_;
        out.v = v_;
    }

    void give_up(Out& out) {
        centering_ = false;
        out.lost = true;
    }

    Drag drag_ = Drag::None;
    int frames_ = 0, rest_ = 8;
    float u_ = 0.5f, v_ = 0.5f;
    bool centering_ = false;
    int strokes_ = 0;
    float goal_x_ = 0, goal_y_ = 0, last_ = 0, aim_y_ = 0, flip_ = 1;
    float scroll_ = 0, pinch_from_ = 0;
    bool holding_ = false, pinching_ = false, both_used_ = false, both_was_ = false, other_was_ = false;
    int zoomed_for_ = 0, aimed_for_ = 0, waiting_ = 0;
    int right_frames_ = 0, middle_frames_ = 0;
};

}  // namespace hvr
