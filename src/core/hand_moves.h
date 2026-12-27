// Moving with your hands: taking hold of blocks to climb, and swim strokes.
// Platform-free. The server plugin decides what can be held and moves you;
// this decides which hand holds on and what a stroke pushes.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

#include "vrmath.h"

namespace hvr {

// The plugin's answer, "MOVE id touch state swim": the hands that could take
// hold now (1 left + 2 right), how the hold goes and whether strokes swim.
struct MoveAnswer {
    enum class State { None, Hold, Over, Lost };
    int id = 0, touch = 0;
    State state = State::None;
    bool swim = false;
};

inline bool parse_move(const std::string& line, MoveAnswer& out) {
    char state[8]{};
    int swim = 0;
    MoveAnswer a;
    if (std::sscanf(line.c_str(), "MOVE %d %d %7s %d", &a.id, &a.touch, state, &swim) != 4) return false;
    const std::string s = state;
    if (s == "none") a.state = MoveAnswer::State::None;
    else if (s == "hold") a.state = MoveAnswer::State::Hold;
    else if (s == "over") a.state = MoveAnswer::State::Over;
    else if (s == "lost") a.state = MoveAnswer::State::Lost;
    else return false;
    a.swim = swim == 1;
    out = a;
    return true;
}

// Which hand holds on. A grip pressed at a block takes hold; of two, the last
// one pulls you, and letting go of it leaves you on the other.
struct ClimbHands {
    static constexpr uint64_t kFresh = 400;   // ms an answer counts for
    bool grip[2] = {};   // this grip took hold: it does nothing else until it's let go
    bool took[2] = {};   // just now
    int holder = -1;     // the hand that pulls you, -1 none
    int touch = 0;
    bool swim = false, over = false;

    // down: the grip buttons. free: whether that grip may take hold now.
    void step(const bool down[2], const bool free[2], bool available, uint64_t now) {
        if (now - answered_at_ > kFresh) touch = 0, swim = over = false;
        for (int hand = 0; hand < 2; ++hand) {
            took[hand] = available && down[hand] && !was_down_[hand] && free[hand] && (touch & (1 << hand));
            if (took[hand]) {
                grip[hand] = true;
                holder = hand;
                took_id_ = last_id_ + 1;
            }
            if (!down[hand]) grip[hand] = false;
            was_down_[hand] = down[hand];
        }
        if (!available) holder = -1;
        if (holder >= 0 && !grip[holder]) {
            const int other = 1 - holder;
            holder = available && grip[other] && !broken_[other] ? other : -1;
            if (holder >= 0) took_id_ = last_id_ + 1;
        }
        for (int hand = 0; hand < 2; ++hand)
            if (!grip[hand]) broken_[hand] = false;
    }

    // You're being moved by your hands: held on, or on the way over a ledge.
    bool moving() const { return holder >= 0 || over; }

    int next_id() { return ++last_id_; }

    // Returns whether the hold was just lost.
    bool take(const MoveAnswer& a, uint64_t now) {
        answered_at_ = now;
        touch = a.touch, swim = a.swim;
        over = a.state == MoveAnswer::State::Over;
        // An answer from before this hand took hold says nothing about it.
        if (a.state != MoveAnswer::State::Lost || holder < 0 || a.id < took_id_) return false;
        broken_[holder] = true;
        holder = -1;
        return true;
    }

    void forget_plugin() {
        holder = -1, touch = 0;
        swim = over = false;
        broken_[0] = grip[0], broken_[1] = grip[1];
    }

private:
    bool was_down_[2] = {}, broken_[2] = {};
    int last_id_ = 0, took_id_ = 0;
    uint64_t answered_at_ = 0;
};

// Holding on, your view hangs from the hand that has the hold, so it moves with
// your arm at once and your character catches up. How far the view may be from
// Hytale's camera for that, in blocks: enough for a quick pull, or for your
// character being stopped by a wall, without seeing far beyond where you are.
constexpr float kHoldReach = 0.8f;

// How fast your character should go while you hold on: opposite to the hand,
// plus toward where the view is, off away from Hytale's camera. More than this
// a second would overshoot, as the camera answers about a tenth of a second late.
inline Vec3 climb_speed(Vec3 hand_velocity, Vec3 off) {
    constexpr float kCatchUp = 5.0f;
    return off * kCatchUp - hand_velocity;
}

// Your head may be this far to the side of your character while water or a leap
// carries you: leaning is yours, but where you walked to in your room isn't.
constexpr float kLeanReach = 0.3f;

// Where your head goes next, from `off` to the side of your character: back to
// within `reach` of it, quickly at first. Height stays as it is.
inline Vec3 settle_over_character(Vec3 off, float reach, float dt) {
    const float away = std::sqrt(off.x * off.x + off.z * off.z);
    if (away <= reach || away <= 0) return off;
    const float left = (reach + (away - reach) * std::exp(-3.0f * dt)) / away;
    return {off.x * left, off.y, off.z * left};
}

// How far the view may still be from the camera, dt after the hold's reach was
// `reach`: it slides back to the usual `rest` instead of jumping.
inline float reach_after_hold(float reach, float rest, float dt) {
    return std::fmax(rest, reach - 1.5f * dt);
}

// How much of a hand's movement in water is a stroke, 0..1: pulling back,
// down or to the side, not reaching ahead again. look: where you look.
inline float stroke_share(Vec3 velocity, Vec3 look) {
    const float speed = length(velocity);
    if (speed < 0.5f) return 0;
    return std::clamp((0.25f - dot(velocity * (1 / speed), look)) / 0.5f, 0.0f, 1.0f);
}

// What a hand's movement over dt pushes a swimmer by, blocks per second:
// opposite to the hand, more for a quick stroke than a slow one. Water slows you
// again within a second (see SWIM in the plugin's MoveHandler), so a pull with
// both arms takes you about three blocks.
inline Vec3 stroke_push(Vec3 velocity, Vec3 look, float dt) {
    const float speed = length(velocity);
    const float strength = 8.0f * std::clamp(speed / 1.5f, 0.5f, 1.4f);
    Vec3 push = velocity * (-strength * stroke_share(velocity, look) * dt);
    // Lifting your arms for the next stroke doesn't sink you; to dive, look down.
    if (push.y < 0 && look.y > -0.3f) push.y = 0;
    return push;
}

// In water only a flick ahead is a swing at something; the rest are strokes.
inline bool swings_in_water(Vec3 velocity, Vec3 look) {
    const float speed = length(velocity);
    return speed > 0.01f && dot(velocity * (1 / speed), look) > 0.25f;
}

}  // namespace hvr
