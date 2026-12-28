// How a held item is shaped, from the points of its model: which way it's
// long, which end is the handle, which way its head or blade sticks out, and
// where along it a hand holds it. Platform-free so it can be tested.
#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

#include "vrmath.h"

namespace hvr {

// What's known about how an item is modeled. Hytale's items stand +y up and
// face +z, and those with alike ends or sides (a bow, a crossbow's limbs, a
// shield) can't be told from their points, so these go by the model's axes.
enum class ItemFacing {
    Guess,        // from its points
    Bow,          // stands up y, string at -z
    Crossbow,     // stock along z, limbs along x
    Gun,          // barrel along z, grip down
    ShieldLeft,   // stands up y, its front (+x) out to the left
    ShieldRight,  // the same turned around, its front out to the right
};

struct ItemMeasure {
    bool ok = false;
    int long_axis = 0, side_axis = 1;  // 0 x, 1 y, 2 z of the item's own axes
    float length = 0, width = 0;       // along the long and side axes
    Vec3 center;                       // middle of the item's box
    // The same point moved sideways onto the handle's own line, which an
    // axe's one-sided head pulls the box's middle away from.
    Vec3 handle_center;
    Vec3 up;                           // unit, along the long axis from the handle toward the head
    Vec3 out;                          // unit, along the side axis, the way the head sticks out
    // Where a hand holds it by its handle, along up from the center: at the
    // item's own origin when that sits on the handle (Hytale's hand holds an
    // item there) when that is what told the handle apart, else a little way
    // up from the handle's end.
    float grip = 0;
    bool grip_at_origin = false;
    // How the handle end was told apart: by the item's origin sitting near
    // one end, else by that end being the thinner one.
    bool handle_by_origin = false;
    float tip = 0;  // from the grip to the far end, along up
};

namespace item_shape_detail {

inline float axis(const Vec3& p, int a) { return a == 0 ? p.x : a == 1 ? p.y : p.z; }

inline Vec3 unit(int a, float sign) {
    Vec3 v{};
    (a == 0 ? v.x : a == 1 ? v.y : v.z) = sign;
    return v;
}

// How wide the item is across its long axis among the points whose
// coordinate along it lies in [from, to].
inline float width_between(const std::vector<Vec3>& points, int a, float from, float to) {
    const int b = (a + 1) % 3, c = (a + 2) % 3;
    float lo_b = 1e30f, hi_b = -1e30f, lo_c = 1e30f, hi_c = -1e30f;
    bool any = false;
    for (const Vec3& p : points) {
        const float s = axis(p, a);
        if (s < from || s > to) continue;
        any = true;
        lo_b = std::min(lo_b, axis(p, b)), hi_b = std::max(hi_b, axis(p, b));
        lo_c = std::min(lo_c, axis(p, c)), hi_c = std::max(hi_c, axis(p, c));
    }
    return any ? std::max(hi_b - lo_b, hi_c - lo_c) : -1.0f;
}

// Mean coordinate along b of the points whose coordinate along a lies in [from, to].
inline bool mean_between(const std::vector<Vec3>& points, int a, int b, float from, float to, float& mean) {
    double sum = 0;
    int n = 0;
    for (const Vec3& p : points) {
        const float s = axis(p, a);
        if (s < from || s > to) continue;
        sum += axis(p, b);
        ++n;
    }
    if (n == 0) return false;
    mean = static_cast<float>(sum / n);
    return true;
}

}  // namespace item_shape_detail

// points: the item's vertices (or, lacking those, its parts' pivots) in its
// own units, with the item's origin at 0. An item that doesn't lie the way its
// facing says (a mod's own) is measured from its points instead.
inline ItemMeasure measure_item(const std::vector<Vec3>& points, ItemFacing facing = ItemFacing::Guess) {
    using namespace item_shape_detail;
    ItemMeasure m;
    if (points.size() < 2) return m;
    Vec3 lo = points[0], hi = points[0], mean{};
    for (const Vec3& p : points) {
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
        mean = mean + p * (1.0f / static_cast<float>(points.size()));
    }
    const Vec3 center = (lo + hi) * 0.5f, extent = hi - lo;
    const float e[3] = {extent.x, extent.y, extent.z};
    int a = 0;
    for (int i = 1; i < 3; ++i)
        if (e[i] > e[a]) a = i;
    int b = (a + 1) % 3;
    if (e[(a + 2) % 3] > e[b]) b = (a + 2) % 3;
    const bool crossbow = facing == ItemFacing::Crossbow, ahead = crossbow || facing == ItemFacing::Gun;
    const int modeled = ahead ? 2 : 1;  // the axis it's modeled along
    // A crossbow is wider than long, and a round shield about as wide.
    const bool known = facing != ItemFacing::Guess && e[modeled] >= 0.5f * e[a];
    if (known) a = modeled, b = crossbow ? 0 : ahead ? 1 : 2;
    const float c[3] = {center.x, center.y, center.z}, avg[3] = {mean.x, mean.y, mean.z};
    // Else a crossbow's stock runs the way its parts sit lopsided.
    if (!known && crossbow && e[b] > 0 && e[a] > 0 && std::fabs(avg[b] - c[b]) / e[b] > std::fabs(avg[a] - c[a]) / e[a])
        std::swap(a, b);
    const float length = e[a];
    if (length < 2.0f) return m;  // too small to tell
    m.long_axis = a, m.side_axis = b;
    m.length = length, m.width = e[b];
    m.center = center;

    // Which end is the handle. Hytale's hand holds an item at its origin, so
    // an origin well off the middle marks the handle's end. With the origin
    // near the middle, the handle is the thinner end (a pickaxe's shaft
    // against its head).
    float sign = 0;  // +1: the head is toward +a
    const float origin = -c[a];  // the origin, along a, from the middle
    if (known) {
        sign = 1;
    } else if (crossbow) {
        sign = avg[a] >= c[a] ? 1.0f : -1.0f;
    } else if (std::fabs(origin) > 0.15f * length) {
        sign = origin < 0 ? 1.0f : -1.0f;
        m.handle_by_origin = true;
    } else {
        const float end = 0.15f * length;
        const float low = width_between(points, a, c[a] - length * 0.5f, c[a] - length * 0.5f + end);
        const float high = width_between(points, a, c[a] + length * 0.5f - end, c[a] + length * 0.5f);
        if (low >= 0 && high >= 0 && std::fabs(low - high) > 0.15f * std::max(low, high))
            sign = low < high ? 1.0f : -1.0f;
        else
            sign = c[a] >= 0 ? 1.0f : -1.0f;
    }
    m.up = unit(a, sign);

    // The head sticks out the side where it crowds, against the handle's line
    // (an axe's blade, a pickaxe's longer pick); else where the item's
    // points crowd overall.
    const float half = length * 0.5f;
    const float head_from = sign > 0 ? c[a] + 0.1f * length : c[a] - half;
    const float head_to = sign > 0 ? c[a] + half : c[a] - 0.1f * length;
    const float handle_from = sign > 0 ? c[a] - half : c[a] + 0.2f * length;
    const float handle_to = sign > 0 ? c[a] - 0.2f * length : c[a] + half;
    float head_b = 0, handle_b = 0;
    float side = avg[b] >= c[b] ? 1.0f : -1.0f;
    if (!crossbow && mean_between(points, a, b, head_from, head_to, head_b) &&
        mean_between(points, a, b, handle_from, handle_to, handle_b) &&
        std::fabs(head_b - handle_b) > 0.02f * std::max(e[b], 1.0f))
        side = head_b >= handle_b ? 1.0f : -1.0f;
    if (known) side = facing == ItemFacing::Bow || facing == ItemFacing::ShieldLeft ? 1.0f : -1.0f;
    m.out = unit(b, side);

    // The handle's line: through the middle of its end.
    m.handle_center = center;
    const float end_from = sign > 0 ? c[a] - half : c[a] + half - 0.15f * length;
    const float end_to = sign > 0 ? c[a] - half + 0.15f * length : c[a] + half;
    Vec3 end_lo{1e30f, 1e30f, 1e30f}, end_hi{-1e30f, -1e30f, -1e30f};
    bool any_end = false;
    for (const Vec3& p : points) {
        if (axis(p, a) < end_from || axis(p, a) > end_to) continue;
        any_end = true;
        end_lo = {std::min(end_lo.x, p.x), std::min(end_lo.y, p.y), std::min(end_lo.z, p.z)};
        end_hi = {std::max(end_hi.x, p.x), std::max(end_hi.y, p.y), std::max(end_hi.z, p.z)};
    }
    if (any_end) {
        m.handle_center = (end_lo + end_hi) * 0.5f;
        (a == 0 ? m.handle_center.x : a == 1 ? m.handle_center.y : m.handle_center.z) = c[a];
    }

    if (known && (facing == ItemFacing::ShieldLeft || facing == ItemFacing::ShieldRight)) {
        // A shield is held by the bar behind its middle.
        m.handle_center = center - Vec3{0.2f * e[0], 0, 0};
        m.tip = half;
        m.ok = true;
        return m;
    }

    // Where the handle is held, along up from the middle.
    const float origin_up = origin * sign;  // the origin, along up, from the middle
    const float handle_end = -half;
    if (m.handle_by_origin && origin_up > handle_end + 0.02f * length) {
        m.grip = origin_up;
        m.grip_at_origin = true;
    } else {
        m.grip = handle_end + 0.15f * length;
    }
    m.tip = half - m.grip;
    m.ok = true;
    return m;
}

// Where your other hand reloads a crossbow, in its grip's frame (meters: +z
// ahead along the stock, -y up out of it): over the stock, just behind the
// string. tip is how far its front is from the grip.
inline Vec3 reload_spot(float tip) { return {0, -(0.14f * tip + 0.04f), std::max(0.55f * tip, 0.14f)}; }

// How long the marked place for your other hand is, meters.
constexpr float kOffHandSpot = 0.1f;

// Where on a held item your other hand can take hold, to mark it: the middle
// of the marked place, in meters up the item from your grip (negative is
// below it). It follows along, where your other hand is, but stays on the
// item (tip above the grip, tail below), within reach and clear of the hand
// already there. A handle that ends just under your hand can be held there too,
// but only once it slides up by handle_slide. False when the item has no room
// for a second hand.
constexpr float kNearestOffHand = 0.1f, kShortHandle = 0.07f;
inline bool off_hand_spot(float along, float reach, float tip, float tail, float& spot) {
    const float half = kOffHandSpot * 0.5f, nearest = kNearestOffHand;
    const float above = std::min(reach, tip) - half, below = std::max(std::min(reach, tail) - half, nearest);
    const bool can_above = above >= nearest, can_below = tail >= kShortHandle && reach >= nearest + half;
    if (!can_above && !can_below) return false;
    if (can_below && (along < 0 || !can_above)) spot = -std::clamp(-along, nearest, below);
    else spot = std::clamp(along, nearest, above);
    return true;
}

// How far your main hand goes up a handle too short below it for both, meters.
inline float handle_slide(float tail) { return std::max(kNearestOffHand + kOffHandSpot * 0.5f - tail, 0.0f); }

}  // namespace hvr
