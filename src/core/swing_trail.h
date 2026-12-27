// The streak a blade leaves in the air when you swing it. Hytale draws its own
// behind the swing animation, which a real swing never plays. Platform-free.
#pragma once

#include <algorithm>
#include <cmath>
#include <deque>
#include <vector>

#include "vrmath.h"

namespace hvr {

struct TrailVertex {
    float x, y, z;
    float strength, across;  // 0..1: how much it shows, and from the grip side to the tip
};

class SwingTrail {
public:
    static constexpr float kLife = 0.16f;  // seconds, about as long as Hytale's

    void clear() { blades_.clear(), last_known_ = false; }

    // This frame's blade, near the grip and at its tip. The streak starts
    // once the tip moves at from, and shows in full at twice that (m/s).
    void step(Vec3 inner, Vec3 tip, float from, float dt) {
        dt = std::max(dt, 1e-4f);
        for (Blade& b : blades_) b.age += dt;
        while (!blades_.empty() && blades_.front().age > kLife) blades_.pop_front();
        const float moved = last_known_ ? length(tip - last_tip_) : 0.0f;
        // A controller that lost tracking comes back somewhere else at once.
        if (moved > 1.2f) blades_.clear();
        const float speed = moved > 1.2f ? 0.0f : moved / dt;
        last_tip_ = tip, last_known_ = true;
        blades_.push_back({inner, tip, 0, std::clamp((speed - from) / std::max(from, 0.1f), 0.0f, 1.0f)});
    }

    // The streak as triangles, rounded between frames so that a fast swing
    // is an arc and not a few flat pieces. Empty when there's nothing to see.
    void build(std::vector<TrailVertex>& out) const {
        out.clear();
        const int n = static_cast<int>(blades_.size());
        const bool any = std::any_of(blades_.begin(), blades_.end(), [](const Blade& b) { return b.strength > 0; });
        if (n < 2 || !any) return;
        constexpr int kSteps = 5;
        Edge last = edge(0, 0);
        for (int i = 0; i + 1 < n; ++i) {
            for (int k = 1; k <= kSteps; ++k) {
                const Edge next = edge(i, static_cast<float>(k) / kSteps);
                if (last.strength > 0.004f || next.strength > 0.004f) {
                    const TrailVertex a = vertex(last, false), b = vertex(last, true), c = vertex(next, true),
                                      d = vertex(next, false);
                    out.insert(out.end(), {a, b, c, a, c, d});
                }
                last = next;
            }
        }
    }

private:
    struct Blade {
        Vec3 inner, tip;
        float age, strength;
    };
    struct Edge {
        Vec3 inner, tip;
        float strength;
    };

    static TrailVertex vertex(const Edge& e, bool tip) {
        const Vec3 p = tip ? e.tip : e.inner;
        return {p.x, p.y, p.z, e.strength, tip ? 1.0f : 0.0f};
    }

    static Vec3 curve(Vec3 a, Vec3 b, Vec3 c, Vec3 d, float t) {
        return (b * 2 + (c - a) * t + (a * 2 - b * 5 + c * 4 - d) * (t * t) + (b * 3 - a - c * 3 + d) * (t * t * t)) * 0.5f;
    }

    // Between blade i and the next one.
    Edge edge(int i, float t) const {
        const int last = static_cast<int>(blades_.size()) - 1;
        const auto at = [&](int k) -> const Blade& { return blades_[static_cast<size_t>(std::clamp(k, 0, last))]; };
        const Blade &a = at(i - 1), &b = at(i), &c = at(i + 1), &d = at(i + 2);
        const float left = std::clamp(1 - (b.age + (c.age - b.age) * t) / kLife, 0.0f, 1.0f);
        Edge e;
        e.tip = curve(a.tip, b.tip, c.tip, d.tip, t);
        // It narrows toward the tip as it fades.
        const Vec3 inner = curve(a.inner, b.inner, c.inner, d.inner, t);
        e.inner = e.tip + (inner - e.tip) * (0.25f + 0.75f * left);
        e.strength = (b.strength + (c.strength - b.strength) * t) * left;
        return e;
    }

    std::deque<Blade> blades_;  // oldest first
    Vec3 last_tip_;
    bool last_known_ = false;
};

}  // namespace hvr
