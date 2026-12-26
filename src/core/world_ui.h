// Platform-free logic for the UI Hytale hangs on things in the world: health
// bars and damage numbers. Hytale works out where they go on its flat screen
// and draws them with the rest of its HUD, in the same draws. This finds them
// among the HUD's quads, works out how far away the mob they belong to is, and
// gives the matrix that puts them there for an eye.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

#include "stereo_math.h"

namespace hvr::world_ui {

struct Rect {
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;  // top left and bottom right, in Hytale's UI pixels
    float width() const { return x1 - x0; }
    float height() const { return y1 - y0; }
};

inline Rect join(const Rect& a, const Rect& b) {
    return {std::fmin(a.x0, b.x0), std::fmin(a.y0, b.y0), std::fmax(a.x1, b.x1), std::fmax(a.y1, b.y1)};
}

inline bool inside(const Rect& in, const Rect& out, float slack) {
    return in.x0 >= out.x0 - slack && in.y0 >= out.y0 - slack && in.x1 <= out.x1 + slack && in.y1 <= out.y1 + slack;
}

// One of the HUD's quads.
struct Quad {
    Rect rect;
    float texels_w = 0, texels_h = 0;  // the piece of texture it shows; 0 when not known
    bool glyph = false;
    float fill_alpha = 1;
    float outline[4] = {};  // glyphs only
};

struct Element {
    size_t first = 0, count = 0;  // its quads
    Rect rect;
    bool text = false;
    int bar = -1;  // for a fill whose frame came in an earlier draw, which of those
};

// HealthBarContainer.png, HealthBarFill.png (Client\Data\Game\Interface\InGame\EntityUI).
constexpr float kBarWidth = 164, kBarHeight = 12, kFillHeight = 8;

// A health bar's frame, at whatever size it's drawn.
inline bool is_bar(const Quad& q) {
    if (q.glyph || q.rect.width() < 8 || q.rect.height() <= 0) return false;
    if (std::fabs(q.texels_w - kBarWidth) > 1.5f || std::fabs(q.texels_h - kBarHeight) > 1.5f) return false;
    const float shape = q.rect.width() / q.rect.height() / (kBarWidth / kBarHeight);
    return shape > 0.75f && shape < 1.33f;  // small ones round to whole pixels
}

// What fills the bar, drawn after its frame.
inline bool is_fill(const Quad& q, const Rect& bar) {
    return !q.glyph && std::fabs(q.texels_h - kFillHeight) <= 1.5f && inside(q.rect, bar, 1.5f);
}

// CombatText.ui is the only text outlined in black at 0.8.
inline bool is_combat_text(const Quad& q) {
    if (!q.glyph || q.outline[3] <= 0.004f || q.fill_alpha <= 0.004f) return false;
    if (q.outline[0] > 0.01f || q.outline[1] > 0.01f || q.outline[2] > 0.01f) return false;
    // Fading out scales both.
    return std::fabs(q.outline[3] / q.fill_alpha - 0.8f) < 0.05f || std::fabs(q.outline[3] - 0.8f) < 0.01f;
}

// bars: frames found in this frame's earlier draws.
inline std::vector<Element> find_elements(const std::vector<Quad>& quads, const std::vector<Rect>& bars = {}) {
    std::vector<Element> found;
    for (size_t i = 0; i < quads.size();) {
        Element e;
        e.first = i;
        e.rect = quads[i].rect;
        if (is_bar(quads[i])) {
            for (++i; i < quads.size() && is_fill(quads[i], e.rect); ++i) {}
        } else if (is_combat_text(quads[i])) {
            e.text = true;
            for (++i; i < quads.size() && is_combat_text(quads[i]); ++i) {
                // The next number starts somewhere else.
                const Rect& r = quads[i].rect;
                const float tall = std::fmax(e.rect.height(), r.height());
                if (r.x0 < e.rect.x1 - tall || r.x0 > e.rect.x1 + tall || r.y0 > e.rect.y1 || r.y1 < e.rect.y0) break;
                e.rect = join(e.rect, r);
            }
        } else {
            for (size_t b = 0; b < bars.size() && e.bar < 0; ++b)
                if (is_fill(quads[i], bars[b])) e.bar = static_cast<int>(b);
            ++i;
            if (e.bar < 0) continue;
        }
        e.count = i - e.first;
        found.push_back(e);
    }
    return found;
}

// A model Hytale drew in the world: its feet, relative to the camera, and height.
struct Body {
    Vec3 feet;
    float height = 1.8f;
};

struct Placed {
    bool found = false;
    float depth = 0;  // world units ahead of Hytale's camera
    float off = 0;    // how far from the body's middle line it was, in half screen widths
};

// Which body the element whose middle is at x, y (-1..1) hangs over. Hytale puts
// it straight above the middle of a mob, so the mob is the one whose upright line
// passes through it. Damage numbers drift off to the side.
inline Placed find_body(float x, float y, bool text, const Mat4& projection, const Mat4& view,
                        const std::vector<Body>& bodies) {
    Placed best;
    const Mat4 vp = projection * view;
    const float tall = projection.at(0, 0) / projection.at(1, 1);  // of y, in half widths
    float best_score = text ? 0.3f : 0.05f;
    const auto clip = [&](Vec3 p, int row) {
        return vp.at(row, 0) * p.x + vp.at(row, 1) * p.y + vp.at(row, 2) * p.z + vp.at(row, 3);
    };
    for (const Body& body : bodies) {
        // Your own body, and what it holds.
        if (body.feet.x * body.feet.x + body.feet.z * body.feet.z < 0.36f) continue;
        // How far up the line is at the element's height on screen.
        const float slope = vp.at(1, 1) - y * vp.at(3, 1);
        float up = body.height;
        if (std::fabs(slope) > 1e-4f) up = -(clip(body.feet, 1) - y * clip(body.feet, 3)) / slope;
        up = std::fmax(0.2f, std::fmin(body.height * 1.5f + 2.0f, up));
        const Vec3 at = body.feet + Vec3{0, up, 0}, top = body.feet + Vec3{0, body.height, 0};
        const float w = clip(at, 3), top_w = clip(top, 3);
        if (w < 0.2f || top_w < 0.2f) continue;
        const float dx = clip(at, 0) / w - x, dy = (clip(at, 1) / w - y) * tall;
        const float off = std::sqrt(dx * dx + dy * dy);
        // Of mobs in line behind each other, the one whose head is nearest.
        const float score = off + 0.1f * std::fabs(clip(top, 1) / top_w - y) * tall;
        if (score >= best_score) continue;
        best_score = score;
        best = {true, w, off};
    }
    return best;
}

// Moves what ui (Hytale's matrix for its UI) draws onto a sheet facing Hytale's
// camera, depth ahead of it: from the camera it looks the same as before.
// eye_from_mono turns Hytale's clip space into the eye's.
inline Mat4 place(const Mat4& ui, const Mat4& projection, const Mat4& eye_from_mono, float depth) {
    Mat4 sheet;
    sheet.at(0, 0) = sheet.at(1, 1) = sheet.at(3, 3) = depth;
    sheet.at(2, 2) = 0;
    sheet.at(2, 3) = projection.at(2, 3) - projection.at(2, 2) * depth;
    return eye_from_mono * sheet * ui;
}

}  // namespace hvr::world_ui
