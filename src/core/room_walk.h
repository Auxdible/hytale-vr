#pragma once

#include <algorithm>
#include <cmath>

#include "controls.h"
#include "vrmath.h"

namespace hvr {

// How Hytale moves a walking character, as its client does it 60 times a second
// on ordinary ground. The keys only say which way and how fast to end up; how
// soon you get there and how far you coast after letting go comes from here.
struct WalkModel {
    static constexpr float kTick = 1.0f / 60;
    static constexpr float kBase = 5.5f;   // blocks a second, running ahead
    static constexpr float kKept = 0.82f;  // speed left after each tick
    static constexpr float kGrip = 0.18f;  // share of the wanted speed gained in one

    float x = 0, z = 0;            // where it is, in the world
    float vx = 0, vz = 0;          // blocks a second
    float ahead = 0, aside = 0;    // the keys, eased over two ticks
    float ramp = 0;                // the push builds up over the first ticks

    static float ease(float now, bool plus, bool minus) {
        if (plus != minus) return plus ? std::fmin(1.0f, now + 0.5f) : std::fmax(-1.0f, now - 0.5f);
        return now > 0 ? std::fmax(0.0f, now - 0.5f) : std::fmin(0.0f, now + 0.5f);
    }

    static float speed(float ahead, bool slow, bool crouched) {
        if (crouched) return kBase * (ahead > 0 ? 0.55f : ahead < 0 ? 0.4f : 0.45f);
        if (slow) return kBase * 0.3f;
        return kBase * (ahead > 0 ? 1.0f : ahead < 0 ? 0.65f : 0.8f);
    }

    void tick(const MoveKeys& keys, bool slow, bool crouched, float yaw) {
        ahead = ease(ahead, keys.forward, keys.back);
        aside = ease(aside, keys.right, keys.left);
        vx *= kKept, vz *= kKept;
        const float push = std::sqrt(ahead * ahead + aside * aside);
        if (push > 0.01f) {
            const float s = std::sin(yaw), c = std::cos(yaw);
            const float dx = (-s * ahead + c * aside) / push, dz = (-c * ahead - s * aside) / push;
            const float want = speed(ahead, slow, crouched), more = want - (vx * dx + vz * dz);
            if (more > 0) {
                const float gain = std::fmin(kGrip * want, more);
                ramp = std::fmin(gain, ramp + want / kBase * 0.1f * gain);
                vx += dx * ramp, vz += dz * ramp;
            }
        } else {
            ramp *= 0.1f;
        }
        x += vx * kTick, z += vz * kTick;
    }
};

// Room-scale walking: keeps your character under your head by pressing the
// movement keys, and Hytale's Walk key for the slow pace of real steps. It looks
// ahead with WalkModel, so it starts soon, keeps pace, and lets go early enough
// to coast to a stop where you are.
struct RoomWalker {
    static constexpr float kStart = 0.12f;  // world units off before a step; less is swaying
    static constexpr float kStop = 0.05f;   // close enough
    static constexpr int kLate = 2;         // ticks until Hytale's camera shows what a key did
    static constexpr float kStuckAfter = 0.5f, kTryAgain = 3.0f;  // seconds
    static constexpr float kPushed = 1.0f, kFasterThanRunning = 8.0f;

    struct Out {
        MoveKeys keys;
        bool slow = false;    // hold Hytale's Walk key too
        bool pushed = false;  // something other than these keys is moving the character
    };

    bool walking = false;

    void reset() { *this = RoomWalker{}; }

    // head, body: where your head and the character are in the world, of which
    // only the horizontal part counts. yaw: which way the character faces.
    // can_slow: whether there's a Walk key to hold. steered: the stick moves the
    // character, so it counts as pushed until it has come to a stop after that.
    Out step(Vec3 head, Vec3 body, float yaw, float dt, bool crouched, bool can_slow, bool steered = false) {
        dt = std::clamp(dt, 0.001f, 0.25f);
        if (!known_) start(head, body);
        follow(head, body, yaw, dt, crouched, steered);
        if (out_.pushed) return out_;

        const float off_x = head.x - body.x, off_z = head.z - body.z;
        const float off = std::sqrt(off_x * off_x + off_z * off_z);
        const float pace = std::sqrt(head_vx_ * head_vx_ + head_vz_ * head_vz_);
        if (!walking && off > kStart) walking = true, stuck_ = 0, stuck_x_ = body.x, stuck_z_ = body.z;
        if (walking && off < kStop && pace < 0.2f && std::hypot(body_vx_, body_vz_) < 0.5f) walking = false;
        if (walking && blocked(head, body, dt)) walking = false;
        if (!walking) return let_go();

        if ((held_ += dt) < 0.024f) return out_;  // long enough for Hytale to see a key
        held_ = 0;
        choose(head, yaw, crouched, can_slow);
        return out_;
    }

private:
    void start(Vec3 head, Vec3 body) {
        reset();
        known_ = true;
        model_.x = body.x, model_.z = body.z;
        for (WalkModel& m : past_) m = model_;
        last_head_ = head, last_body_ = body;
    }

    Out let_go() {
        out_.keys = {};
        out_.slow = false;
        held_ = 1;
        return out_;
    }

    // Runs the model along with the keys that are down, then puts it right by
    // where the character really is, as far as Hytale's camera shows it by now.
    void follow(Vec3 head, Vec3 body, float yaw, float dt, bool crouched, bool steered) {
        const float blend = 1 - std::exp(-dt / 0.06f);
        head_vx_ += ((head.x - last_head_.x) / dt - head_vx_) * blend;
        head_vz_ += ((head.z - last_head_.z) / dt - head_vz_) * blend;
        const float quick = 1 - std::exp(-dt / 0.03f);
        body_vx_ += ((body.x - last_body_.x) / dt - body_vx_) * quick;
        body_vz_ += ((body.z - last_body_.z) / dt - body_vz_) * quick;
        last_head_ = head, last_body_ = body;

        for (since_tick_ += dt; since_tick_ >= WalkModel::kTick; since_tick_ -= WalkModel::kTick) {
            for (int i = kLate; i > 0; --i) past_[i] = past_[i - 1];
            model_.tick(out_.keys, out_.slow, crouched, yaw);
            past_[0] = model_;
        }
        const WalkModel& seen = past_[kLate];
        const float dx = body.x - seen.x, dz = body.z - seen.z;
        const float dvx = (body_vx_ - seen.vx) * 0.1f, dvz = (body_vz_ - seen.vz) * 0.1f;
        const auto fix = [&](WalkModel& m) { m.x += dx, m.z += dz, m.vx += dvx, m.vz += dvz; };
        fix(model_);
        for (WalkModel& m : past_) fix(m);

        // Knocked back, dashing, on something that moves, or the stick: more than keys could do,
        // or moving well after the last key was let go.
        const bool any = out_.keys.forward || out_.keys.back || out_.keys.left || out_.keys.right;
        quiet_ = steered ? 1 : any ? 0 : quiet_ + dt;
        const float speed = std::sqrt(body_vx_ * body_vx_ + body_vz_ * body_vz_);
        const bool pushed = steered || speed > kFasterThanRunning ||
                            (quiet_ > 0.35f && speed > (out_.pushed ? 0.5f * kPushed : kPushed));
        if (pushed) walking = false, let_go();
        out_.pushed = pushed;
    }

    // A wall you've walked through in your room stops the character. Pushing on
    // would have it walk in place until you come back.
    bool blocked(Vec3 head, Vec3 body, float dt) {
        const auto apart = [](float x0, float z0, Vec3 b) { return std::hypot(b.x - x0, b.z - z0); };
        if (gave_up_ > 0) {
            gave_up_ -= dt;
            if (gave_up_ > 0 && apart(gave_up_x_, gave_up_z_, head) < 0.12f) return true;
            gave_up_ = 0, stuck_ = 0;
        }
        if (apart(stuck_x_, stuck_z_, body) > 0.05f) stuck_ = 0, stuck_x_ = body.x, stuck_z_ = body.z;
        else stuck_ += dt;
        if (stuck_ < kStuckAfter) return false;
        gave_up_ = kTryAgain, gave_up_x_ = head.x, gave_up_z_ = head.z;
        return true;
    }

    // Tries every way to press the keys for a moment and then let go, and takes
    // the one that keeps the character nearest your head.
    void choose(Vec3 head, float yaw, bool crouched, bool can_slow) {
        static constexpr int kHolds[] = {2, 5, 10}, kAhead = 18;
        Out best;
        float least = 1e9f;
        const auto same = [&](const MoveKeys& k, bool slow) {
            return k.forward == out_.keys.forward && k.back == out_.keys.back && k.left == out_.keys.left &&
                   k.right == out_.keys.right && slow == out_.slow;
        };
        const auto attempt = [&](const MoveKeys& keys, bool slow, int hold) {
            WalkModel m = model_;
            float cost = same(keys, slow) ? 0 : 0.0012f * kAhead;  // changing for next to nothing looks nervous
            for (int i = 1; i <= kAhead; ++i) {
                m.tick(i <= hold ? keys : MoveKeys{}, slow, crouched, yaw);
                // Someone walking keeps going for a moment, but may stop, too.
                const float on = std::fmin(static_cast<float>(i) * WalkModel::kTick, 0.15f);
                const float x = head.x + head_vx_ * on - m.x, z = head.z + head_vz_ * on - m.z;
                cost += x * x + z * z;
            }
            if (cost < least) least = cost, best.keys = keys, best.slow = slow;
        };
        attempt({}, false, 0);
        for (int way = 0; way < 8; ++way) {
            const float angle = static_cast<float>(way) * 0.78539816f;
            const MoveKeys keys = stick_to_keys(std::sin(angle), std::cos(angle), 0.1f);
            for (int hold : kHolds) {
                attempt(keys, false, hold);
                if (can_slow && !crouched) attempt(keys, true, hold);
            }
        }
        out_.keys = best.keys;
        out_.slow = best.slow;
    }

    bool known_ = false;
    Out out_;
    WalkModel model_, past_[kLate + 1];
    float since_tick_ = 0, held_ = 1, quiet_ = 0;
    Vec3 last_head_, last_body_;
    float head_vx_ = 0, head_vz_ = 0, body_vx_ = 0, body_vz_ = 0;
    float stuck_ = 0, stuck_x_ = 0, stuck_z_ = 0;
    float gave_up_ = 0, gave_up_x_ = 0, gave_up_z_ = 0;
};

// Turning swings everything around the headset spot that maps to Hytale's camera
// (`neutral`), which you may have walked away from. This is how far that would
// carry your head, so the view can go back by as much: you turn on the spot.
inline Vec3 turned_away(Vec3 head_from_neutral, float yaw_before, float yaw_now) {
    head_from_neutral.y = 0;
    return transform_direction(rotation_y(yaw_now), head_from_neutral) -
           transform_direction(rotation_y(yaw_before), head_from_neutral);
}

// While the stick walks you, your character comes back under your head so slowly,
// next to that, that it doesn't show. Returns what's left of `off`.
inline Vec3 drift_together(Vec3 off, float dt) {
    constexpr float kDrift = 0.35f;  // world units a second
    off.y = 0;
    const float away = length(off);
    return away <= kDrift * dt ? Vec3{} : off * (1 - kDrift * dt / away);
}

}  // namespace hvr
