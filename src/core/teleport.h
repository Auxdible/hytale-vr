// Platform-free teleport movement: what a push of the movement stick means
// while "Move by teleporting" is on. The server plugin decides where you can
// land; this only decides when to ask it, when to go and when to walk instead.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>

#include "vrmath.h"

namespace hvr {

// The arc's shape in blocks and seconds. ArcMath in the plugin traces the same
// one, so what's drawn is what the plugin checked.
constexpr float kArcSpeed = 8.0f, kArcGravity = 10.0f;

// How far along the arc is after t seconds, from where it leaves the hand.
inline Vec3 arc_offset(Vec3 direction, float t) {
    Vec3 p = direction * (kArcSpeed * t);
    p.y -= 0.5f * kArcGravity * t * t;
    return p;
}

// The plugin's answer to an arc: "ARC id ok t x y z", "ARC id no t" or
// "ARC id walk" (it can't teleport you now: you're swimming, climbing or riding).
struct ArcAnswer {
    enum class Kind { Land, Blocked, Walk };
    int id = 0;
    Kind kind = Kind::Blocked;
    float time = 0;  // how long the arc flies before it stops
    Vec3 landing;    // where your feet go, from Hytale's camera, in its axes
};

inline bool parse_arc(const std::string& line, ArcAnswer& out) {
    if (line.rfind("ARC ", 0) != 0) return false;
    const char* at = line.c_str() + 4;
    char* end = nullptr;
    out = ArcAnswer{};
    out.id = static_cast<int>(std::strtol(at, &end, 10));
    if (end == at) return false;
    const std::string rest = end;
    if (rest == " walk") {
        out.kind = ArcAnswer::Kind::Walk;
        return true;
    }
    const bool lands = rest.rfind(" ok ", 0) == 0;
    if (!lands && rest.rfind(" no ", 0) != 0) return false;
    float values[4]{};
    at = rest.c_str() + 4;
    for (int i = 0; i < (lands ? 4 : 1); ++i) {
        values[i] = std::strtof(at, &end);
        if (end == at || !std::isfinite(values[i])) return false;
        at = end;
    }
    out.time = std::clamp(values[0], 0.0f, 5.0f);
    if (lands) {
        out.kind = ArcAnswer::Kind::Land;
        out.landing = {values[1], values[2], values[3]};
    }
    return true;
}

struct TeleportStick {
    static constexpr uint64_t kAskEvery = 80;     // ms between arcs, about 12 a second
    static constexpr uint64_t kFresh = 500;       // ms an answer counts for
    static constexpr uint64_t kPatience = 500;    // ms to wait for the first one before walking
    static constexpr int kGiveUp = 2;             // pushes without any answer: an older plugin

    // Walking and Spent last until the stick comes back to the middle, so a
    // push never changes its meaning halfway through.
    enum class Phase { Idle, Aiming, Walking, Spent };
    Phase phase = Phase::Idle;
    bool has_answer = false;
    ArcAnswer answer;

    struct Out {
        bool walk = false;  // the stick walks, as without teleporting
        bool ask = false;   // send an arc, numbered id
        bool jump = false;  // go where the last answered arc lands
        int id = 0;
    };

    // The arc to show now, if any.
    bool showing(uint64_t now) const { return phase == Phase::Aiming && has_answer && now - answered_at_ < kFresh; }

    // available: the setting is on, the plugin is there and you're on your own
    // feet in the world. x, y: the stick as pushed, y forward.
    Out step(bool available, float x, float y, float deadzone, uint64_t now) {
        // Aiming starts at a clear push and ends near the middle, so a stick
        // resting at the edge can't flicker between the two.
        const float start = std::fmax(0.4f, deadzone + 0.1f), stop = std::fmax(0.2f, deadzone);
        const float push = std::sqrt(x * x + y * y);
        const bool can = available && !broken_ && silent_ < kGiveUp;
        Out out;
        if (phase == Phase::Aiming) {
            if (!can || y < -start) {
                // A menu opened, you got on something, or you pulled back: no jump.
                phase = push < stop ? Phase::Idle : Phase::Spent;
            } else if (push < stop) {
                out.jump = showing(now) && answer.kind == ArcAnswer::Kind::Land;
                phase = Phase::Idle;
            } else if (!answered_ && now - began_ > kPatience) {
                ++silent_;
                phase = Phase::Walking;
            } else if (now - asked_at_ >= kAskEvery) {
                asked_at_ = now;
                out.ask = true;
                out.id = ++last_id_;
            }
        } else if (push < stop) {
            phase = Phase::Idle;
        } else if (phase == Phase::Idle) {
            if (!can) {
                phase = Phase::Walking;
            } else if (push > start && y > std::fabs(x)) {
                phase = Phase::Aiming;
                has_answer = false;
                began_ = asked_at_ = now;
                out.ask = true;
                out.id = first_id_ = ++last_id_;
            }
        }
        out.walk = phase == Phase::Walking || (phase == Phase::Idle && !can);
        return out;
    }

    // Takes an answer; false for one to an earlier push.
    bool take(const ArcAnswer& a, uint64_t now) {
        // Any answer, however late, means this plugin knows how.
        answered_ = true;
        silent_ = 0;
        if (phase != Phase::Aiming || a.id < first_id_ || a.id > last_id_) return false;
        if (a.kind == ArcAnswer::Kind::Walk) {
            phase = Phase::Walking;
            return false;
        }
        answer = a;
        has_answer = true;
        answered_at_ = now;
        return true;
    }

    // The plugin can check arcs but failed to move you: walk from here on.
    void jump_failed() { broken_ = true; }

    // The link is gone: the next plugin may be another version.
    void forget_plugin() {
        answered_ = broken_ = has_answer = false;
        silent_ = 0;
    }

private:
    bool answered_ = false, broken_ = false;
    int silent_ = 0, first_id_ = 0, last_id_ = 0;
    uint64_t began_ = 0, asked_at_ = 0, answered_at_ = 0;
};

}  // namespace hvr
