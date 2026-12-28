// Rowing a boat: taking hold of the oars, what a stroke through the water does,
// and the movement keys that make Hytale's boat go as you row it.
// Platform-free.
//
// Places are in the boat's own space, in blocks: x to its left, y up, z ahead,
// from the point Hytale places it by. Oar 0 is the left one.
#pragma once

#include <algorithm>
#include <cmath>

#include "controls.h"
#include "vrmath.h"

namespace hvr {

// Hytale moves a boat only by its movement keys. This is its own rule (read
// from its client): what the keys aim for, and how fast the boat gets there.
struct BoatLaw {
    static constexpr float kAhead = 5.0f, kSprint = 8.25f, kBack = -3.0f;  // blocks a second
    static constexpr float kGain = 4.0f, kLose = 3.0f;                     // blocks a second, each second
    static constexpr float kTurn = 1.5707963f;                             // radians a second, whatever the speed
    static constexpr float kTurnEase = 5.0f;

    float speed = 0;
    float turn = 0;  // -1..1, positive to the right

    void step(const MoveKeys& keys, bool sprint, float dt) {
        const float aim = keys.forward == keys.back ? 0 : keys.back ? kBack : sprint ? kSprint : kAhead;
        const bool gains = aim * speed >= 0 && std::fabs(aim) > std::fabs(speed);
        const float most = (gains ? kGain : kLose) * dt;
        speed += std::clamp(aim - speed, -most, most);
        const float to = static_cast<float>(keys.right) - static_cast<float>(keys.left);
        turn += (to - turn) * (1 - std::exp(-kTurnEase * dt));
    }
};

struct Oar {
    static constexpr float kLockX = 0.82f, kLockY = 1.0f, kLockZ = 0.0f;
    static constexpr float kHandle = 0.55f;  // from the lock in to where the hand goes
    static constexpr float kHandleEnd = 0.72f;
    static constexpr float kBlade = 1.9f;    // and out to the blade's tip
    // The blade hangs a little, so it's in the water with your hands low.
    static constexpr float kDroop = 0.17f;
    static constexpr float kWater = 0.42f, kDeep = 0.2f;  // where the water is, and how far under counts fully
    static constexpr float kMostSweep = 1.1f, kMostPitch = 0.6f;

    float sweep = 0;             // the handle's swing ahead, radians
    float pitch = -0.12f;        // and up
    float grip = kHandle;        // how far in from the lock it's held

    static float side(int oar) { return oar == 0 ? 1.0f : -1.0f; }
    static Vec3 lock(int oar) { return {side(oar) * kLockX, kLockY, kLockZ}; }
    // From the lock to your hand, and to the blade.
    Vec3 inward(int oar) const {
        return {-side(oar) * std::cos(pitch) * std::cos(sweep), std::sin(pitch), std::cos(pitch) * std::sin(sweep)};
    }
    Vec3 outward(int oar) const {
        const float down = pitch + kDroop;
        return {side(oar) * std::cos(down) * std::cos(sweep), -std::sin(down), -std::cos(down) * std::sin(sweep)};
    }
    Vec3 handle(int oar) const { return lock(oar) + inward(oar) * grip; }
    Vec3 tip(int oar) const { return lock(oar) + outward(oar) * kBlade; }
    // How much of the blade is in the water, 0..1.
    float depth() const {
        return std::clamp((kWater - kLockY + kBlade * std::sin(pitch + kDroop)) / kDeep, 0.0f, 1.0f);
    }
    // How far a hand is from the piece of the handle it can take.
    float away(int oar, Vec3 palm) const {
        const Vec3 way = inward(oar), from = palm - lock(oar);
        return length(from - way * std::clamp(dot(from, way), 0.3f, kHandleEnd));
    }
    // Turned to the hand that holds it.
    void follow(int oar, Vec3 palm) {
        const Vec3 to = palm - lock(oar);
        // A hand past the lock would throw the oar over.
        const float in = std::fmax(-side(oar) * to.x, 0.12f);
        sweep = std::clamp(std::atan2(to.z, in), -kMostSweep, kMostSweep);
        pitch = std::clamp(std::atan2(to.y, std::sqrt(in * in + to.z * to.z)), -kMostPitch, kMostPitch);
        grip = std::clamp(length(to), 0.3f, kHandleEnd - 0.06f);
    }
};

struct Rowing {
    static constexpr float kReach = 0.17f;   // a hand this near the handle can take it
    // One that closes this near and misses doesn't do its other work either:
    // the right grip's would get you out of the boat.
    static constexpr float kMissed = 0.4f;
    static constexpr float kPower = 8.0f;   // boat speed for each block a second of a handle
    static constexpr float kBite = 3.0f;     // how fast both blades bring the boat to it, per second
    static constexpr float kGlide = 0.2f;    // what the water takes off between strokes, per second
    static constexpr float kTurnBite = 0.22f, kTurnGlide = 2.2f;
    static constexpr float kSprintGain = 1.65f;
    static constexpr float kHold = 0.034f;   // seconds the keys for turning stay
    static constexpr float kStroke = 0.8f;   // slower than this, a blade only drags

    struct In {
        bool available = false;     // you're at the oars, and may use them
        bool valid[2] = {};         // the hands, left and right
        bool down[2] = {};          // their grips
        bool free[2] = {};          // whether that grip may take an oar now
        Vec3 palm[2];
        bool sprint = false;
        bool pull = false;          // pulling the handles goes forward, not pushing them
        float power = 1;
        float measured = 0;         // how fast the boat really goes ahead
        bool measuring = false;
    };
    struct Out {
        bool rowing = false;        // the oars have the boat: use these keys and not the stick's
        MoveKeys keys;
        bool sprint = false;
        bool took[2] = {};          // by hand, just now
        float missed[2] = {};       // by hand: it closed on nothing, this far from the nearest handle
        float splash[2] = {};       // by oar, 0..1: its blade just went in, this hard
        float drag[2] = {};         // by oar, 0..1: how hard the water pulls on it
    };

    Oar oars[2];
    int holder[2] = {-1, -1};  // by oar, the hand on it
    bool grip[2] = {};         // by hand: this grip took an oar, and does nothing else until it's let go
    float speed = 0, turn = 0;  // what your strokes have the boat do; turn as in BoatLaw

    int oar_of(int hand) const { return holder[0] == hand ? 0 : holder[1] == hand ? 1 : -1; }
    // The oar a free hand could take, or -1.
    int reach(int hand) const { return near_[hand]; }

    // stick: what the stick has Hytale do while no hand is on an oar.
    Out step(const In& in, const MoveKeys& stick, bool stick_sprint, float dt) {
        Out out;
        dt = std::fmax(dt, 1e-4f);
        for (int hand = 0; hand < 2; ++hand) {
            const bool pressed = in.down[hand] && !was_down_[hand];
            was_down_[hand] = in.down[hand];
            if (!in.down[hand]) grip[hand] = false;
            const int held = oar_of(hand);
            if (held >= 0 && (!grip[hand] || !in.available)) holder[held] = -1;
            near_[hand] = -1;
            if (!in.available || !in.valid[hand] || !in.free[hand] || oar_of(hand) >= 0) continue;
            float best = kReach, nearest = 9;
            for (int oar = 0; oar < 2; ++oar) {
                const float away = oars[oar].away(oar, in.palm[hand]);
                nearest = std::fmin(nearest, away);
                if (holder[oar] < 0 && away < best) best = away, near_[hand] = oar;
            }
            if (pressed && nearest < kMissed) grip[hand] = true;
            if (pressed && near_[hand] < 0) out.missed[hand] = nearest;
            if (!pressed || near_[hand] < 0) continue;
            holder[near_[hand]] = hand;
            grip[hand] = out.took[hand] = true;
            settle_[near_[hand]] = 0.08f;
            near_[hand] = -1;
        }
        const bool held = holder[0] >= 0 || holder[1] >= 0;
        if (held && !rowing_) speed = law_.speed, turn = law_.turn, lately_ = speed, behind_ = 0;
        // Until the boat has glided out, letting go doesn't stop it. The stick does.
        const bool steered = stick.forward || stick.back || stick.left || stick.right;
        rowing_ = in.available && (held || (rowing_ && !steered && std::fabs(speed) > 0.3f));

        row(in, out, dt);
        if (!rowing_) by_themselves(dt);

        if (rowing_) {
            out.rowing = true;
            choose_keys(out, dt);
        } else {
            speed = turn = 0;
        }
        law_.step(rowing_ ? out.keys : stick, rowing_ ? out.sprint : stick_sprint, dt);
        // Aground, or in a current, it goes otherwise than its rule says.
        if (in.measuring) law_.speed += (in.measured - law_.speed) * std::fmin(1.0f, 1.5f * dt);
        return out;
    }

    void stop() { *this = Rowing{}; }

private:
    void row(const In& in, Out& out, float dt) {
        const float gain = kPower * in.power * (in.sprint ? kSprintGain : 1.0f) * (in.pull ? -1.0f : 1.0f);
        for (int i = 0; i < 2; ++i) {
            Oar& oar = oars[i];
            if (holder[i] < 0) {
                pace_[i] = 0;
                if (rowing_) rest(oar, dt);
                wet_[i] = oar.depth();
                continue;
            }
            const float before = std::sin(oar.sweep) * std::cos(oar.pitch);
            if (in.valid[holder[i]]) oar.follow(i, in.palm[holder[i]]);
            const float moved = (std::sin(oar.sweep) * std::cos(oar.pitch) - before) * Oar::kHandle / dt;
            // Taking it moves it to your hand, which is no stroke.
            settle_[i] = std::fmax(0.0f, settle_[i] - dt);
            pace_[i] += ((settle_[i] > 0 ? 0 : std::clamp(moved, -3.0f, 3.0f)) - pace_[i]) * std::fmin(1.0f, 25.0f * dt);
            const float depth = oar.depth();
            if (depth > 0 && wet_[i] <= 0)
                out.splash[i] = std::clamp(0.3f + std::fabs(pace_[i]) * 0.5f, 0.3f, 1.0f);
            wet_[i] = depth;
            // The blade is still when the boat goes as fast as the oar is worked.
            const float side = Oar::side(i);  // the left one turns the boat right
            const float slip = pace_[i] * gain - (speed + side * turn * kStroke);
            speed += slip * 0.5f * std::fmin(1.0f, kBite * depth * dt);
            turn += side * slip * std::fmin(0.2f, kTurnBite * depth * dt * 3);
            out.drag[i] = depth * std::fmin(1.0f, std::fabs(slip) / 8);
        }
        speed -= speed * std::fmin(1.0f, kGlide * dt);
        turn -= turn * std::fmin(1.0f, kTurnGlide * dt);
        speed = std::clamp(speed, BoatLaw::kBack, BoatLaw::kSprint);
        turn = std::clamp(turn, -1.0f, 1.0f);
    }

    // Blades out of the water, oars straight out.
    static void rest(Oar& oar, float dt) {
        const float follow = std::fmin(1.0f, 4.0f * dt);
        oar.sweep -= oar.sweep * follow;
        oar.pitch += (Oar{}.pitch - oar.pitch) * follow;
        oar.grip += (Oar::kHandle - oar.grip) * follow;
    }

    // Steered with the stick the oars row for you, each its own side.
    void by_themselves(float dt) {
        const float drive[2] = {law_.speed / BoatLaw::kAhead + law_.turn, law_.speed / BoatLaw::kAhead - law_.turn};
        for (int i = 0; i < 2; ++i) {
            const float work = std::clamp(drive[i], -1.6f, 1.6f);
            if (std::fabs(work) < 0.1f) {
                rest(oars[i], dt);
                continue;
            }
            stroke_[i] += dt * (work < 0 ? -1.0f : 1.0f) * (2.5f + 2.5f * std::fabs(work));
            stroke_[i] = std::remainder(stroke_[i], 6.2831853f);
            const float follow = std::fmin(1.0f, 10.0f * dt);
            oars[i].sweep += (-0.45f * std::cos(stroke_[i]) - oars[i].sweep) * follow;
            oars[i].pitch += (0.02f + 0.24f * std::sin(stroke_[i]) - oars[i].pitch) * follow;
            oars[i].grip = Oar::kHandle;
        }
    }

    // The keys go down and up so that the boat's own rule averages out to
    // what the strokes ask for.
    void choose_keys(Out& out, float dt) {
        const float off = speed - law_.speed;
        const float slack = push_ ? 0.0f : 0.12f;
        if (speed > 0.25f && off > slack) push_ = 1;
        else if (speed < -0.25f && -off > slack) push_ = -1;
        else if (std::fabs(speed) < 1.0f && law_.speed > 1.0f) push_ = -1;  // blades held against the way it goes
        else push_ = 0;
        out.keys.forward = push_ > 0, out.keys.back = push_ < 0;
        // One stroke a little harder than the rest isn't sprinting.
        lately_ += (speed - lately_) * std::fmin(1.0f, 1.5f * dt);
        out.sprint = push_ > 0 && lately_ > BoatLaw::kAhead + 0.2f;

        // Small differences between your arms aren't a turn.
        const float want = std::fabs(turn) < 0.05f ? 0 : turn;
        behind_ = want == 0 ? 0 : behind_ + (want - static_cast<float>(way_)) * dt;
        if ((held_ -= dt) <= 0) {
            held_ = kHold;
            const float ask = want + behind_ / kHold;
            way_ = ask > 0.5f ? 1 : ask < -0.5f ? -1 : 0;
        }
        out.keys.right = way_ > 0, out.keys.left = way_ < 0;
    }

    BoatLaw law_;
    bool was_down_[2] = {}, rowing_ = false;
    int near_[2] = {-1, -1};
    float settle_[2] = {}, pace_[2] = {}, wet_[2] = {}, stroke_[2] = {};
    int push_ = 0, way_ = 0;
    float behind_ = 0, held_ = 0, lately_ = 0;
};

// The boat turns under you while your view stays where it was. This is how far
// to turn the view to go along with it.
struct BoatTurn {
    static constexpr float kMost = 0.35f;  // more in a frame is another boat, or a teleport

    // yaw: the boat's, radians. Returns how much it turned since the last call.
    float step(bool aboard, float yaw) {
        const bool known = aboard_ && aboard;
        const float turned = known ? std::remainder(yaw - yaw_, 6.2831853f) : 0;
        aboard_ = aboard;
        yaw_ = yaw;
        return std::fabs(turned) > kMost ? 0 : turned;
    }

private:
    bool aboard_ = false;
    float yaw_ = 0;
};

// Getting out of a boat: the jump button, which does nothing else in one, held
// for a moment. The grips are for the oars there.
struct GetOut {
    static constexpr float kHold = 0.4f;  // seconds

    bool taken = false;  // this press is the boat's: it doesn't jump, once you're out either
    float held = 0;

    // Returns whether to get out now.
    bool step(bool aboard, bool down, float dt) {
        const bool pressed = down && !was_down_;
        was_down_ = down;
        if (!down) taken = false, held = 0;
        if (!aboard) held = 0;
        if (aboard && pressed) taken = true, waiting_ = true;
        if (!aboard || !taken || !waiting_) return false;
        held += dt;
        if (held < kHold) return false;
        waiting_ = false;
        return true;
    }

private:
    bool was_down_ = false, waiting_ = false;
};

// In a boat your head stays over your seat: this far from it you can lean.
// off: from the seat to your head, level. Returns where your head may be.
inline Vec3 lean_from_seat(Vec3 off) {
    constexpr float kLean = 0.5f;
    const float away = std::hypot(off.x, off.z);
    return away > kLean ? off * (kLean / away) : off;
}

// Finds the boat you're in among the bodies Hytale drew, whose places are from
// its camera: a matrix that shrinks to a boat's size, under you.
inline bool is_own_boat(const Mat4& body) {
    constexpr float kSize = 1.0f / 32;  // blocks a model unit: a boat's entity is twice as big as others
    for (int c = 0; c < 3; ++c) {
        const float size = length({body.at(0, c), body.at(1, c), body.at(2, c)});
        if (!(std::fabs(size - kSize) < kSize * 0.05f)) return false;
    }
    if (body.at(1, 1) < 0.8f * kSize) return false;  // it banks, but doesn't lie on its side
    const Vec3 at = position_of(body);
    return std::sqrt(at.x * at.x + at.z * at.z) < 1.6f && at.y < -0.5f && at.y > -3.0f;
}

}  // namespace hvr
