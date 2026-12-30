// Throwing with your arm: what's in your hand leaves it the way and as fast as
// the hand moved, when the trigger is let go or just past the fastest part of
// the throw. Platform-free.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>

#include "vrmath.h"

namespace hvr {

struct ThrowArm {
    static constexpr float kToss = 1.0f;       // meters a second: slower, your hand isn't throwing
    static constexpr float kFlick = 2.4f;      // and from here on, a throw goes off by itself
    static constexpr float kFull = 4.5f;       // as hard as Hytale throws
    static constexpr float kTap = 0.3f;        // seconds: held longer, letting go keeps the item
    static constexpr float kRecent = 0.15f;    // seconds back that count, since fingers let go a little late

    struct Out {
        bool threw = false;   // your arm did: way and power say how
        bool tapped = false;  // a short pull of the trigger with a still hand
        Vec3 way;
        float power = 0;      // 0.15 to 1
    };

    // down: the trigger. velocity: the hand's, meters per second. ahead: the way
    // you look. by_itself: whether a throw goes off with the trigger still
    // down. strength: how hard a throw counts, 1 as it is.
    Out step(bool down, Vec3 velocity, Vec3 ahead, bool by_itself, float strength, float dt) {
        Out out;
        for (Moment& m : moments_) m.age += dt;
        moments_[next_] = {velocity, 0};
        next_ = (next_ + 1) % moments_.size();
        const float speed = length(velocity);
        if (down) {
            if (!was_down_) held_ = peak_ = 0, gone_ = false;
            was_down_ = true;
            held_ += dt;
            if (gone_) return out;
            // Only a hand on its way out counts: a wind-up goes back or up first.
            const bool outward = speed > kFlick && dot(velocity, ahead) > 0.35f * speed;
            if (outward) peak_ = std::max(peak_, speed);
            // Not the pull of the trigger itself.
            if (by_itself && held_ >= 0.12f && peak_ > 0 && speed < 0.8f * peak_) return let_go(ahead, strength);
            return out;
        }
        const bool released = was_down_ && !gone_;
        was_down_ = false;
        gone_ = false;
        if (!released) return out;
        if (fastest().speed >= kToss) return let_go(ahead, strength);
        out.tapped = held_ < kTap;
        return out;
    }

    // The trigger is down and the item still in your hand.
    bool ready() const { return was_down_ && !gone_; }
    // And has been long enough that you mean to throw it, not to tap.
    bool winding() const { return ready() && held_ >= 0.15f; }
    void reset() { *this = ThrowArm{}; }

private:
    struct Moment {
        Vec3 velocity;
        float age = 1;
    };
    struct Fastest {
        Vec3 velocity;
        float speed = 0;
    };

    // The fastest your hand has lately been, over a few frames so that one bad one doesn't count.
    Fastest fastest() const {
        Fastest best;
        for (const Moment& at : moments_) {
            if (at.age > kRecent) continue;
            Vec3 sum;
            float count = 0;
            for (const Moment& m : moments_)
                if (m.age <= kRecent + 0.02f && std::fabs(m.age - at.age) < 0.018f) sum = sum + m.velocity, count += 1;
            const Vec3 mean = sum * (1 / std::max(count, 1.0f));
            if (length(mean) > best.speed) best = {mean, length(mean)};
        }
        return best;
    }

    Out let_go(Vec3 ahead, float strength) {
        const Fastest hand = fastest();
        gone_ = true;
        Out out;
        if (hand.speed < 0.01f) return out;
        out.threw = true;
        out.way = hand.velocity * (1 / hand.speed);
        // Arms miss by a few degrees where a real spear wouldn't: a throw about
        // where you look bends a third of the way there.
        if (dot(out.way, ahead) > 0.82f) out.way = normalize(out.way * 0.67f + ahead * 0.33f);
        out.power = std::clamp(hand.speed * strength / kFull, 0.15f, 1.0f);
        return out;
    }

    std::array<Moment, 40> moments_{};
    size_t next_ = 0;
    bool was_down_ = false;
    bool gone_ = false;
    float held_ = 0;
    float peak_ = 0;
};

// A hand that closes on something flying past: it keeps trying for a moment,
// since nobody is on time to the frame.
struct CatchHand {
    static constexpr float kFor = 0.35f;    // seconds after the grip went down
    static constexpr float kEach = 0.035f;  // between tries
    bool caught = false;                    // until the grip is let go

    // Returns whether to try now. can: the hand is empty and has nothing else to hold.
    bool step(bool grip, bool can, float dt) {
        if (!grip) {
            was_down_ = caught = false;
            left_ = 0;
            return false;
        }
        if (!was_down_ && can) left_ = kFor, wait_ = 0;
        was_down_ = true;
        if (left_ <= 0 || caught || !can) return false;
        left_ -= dt;
        if ((wait_ -= dt) > 0) return false;
        wait_ = kEach;
        return true;
    }

private:
    bool was_down_ = false;
    float left_ = 0, wait_ = 0;
};

// Which way and how fast the middle of what you guard with moves, wrist and all.
struct GuardMotion {
    static constexpr float kMoving = 0.8f;  // meters a second: slower, you're just holding it
    Vec3 velocity;

    // Returns whether it moves enough to meet a blow. known: the hand is tracked.
    bool step(bool known, Vec3 middle, float dt) {
        if (!known || dt <= 0) {
            have_ = false;
            velocity = {};
            return false;
        }
        const Vec3 now = have_ ? (middle - last_) * (1 / dt) : Vec3{};
        velocity = velocity + (now - velocity) * std::min(1.0f, dt * 40);
        last_ = middle;
        have_ = true;
        return length(velocity) > kMoving;
    }

private:
    Vec3 last_;
    bool have_ = false;
};

}  // namespace hvr
