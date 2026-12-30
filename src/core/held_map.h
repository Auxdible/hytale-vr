// Hytale's map as a sheet of paper in your hand, in place of the panel.
#pragma once

#include <string>
#include <vector>

#include "ammo_label.h"
#include "ui_skin.h"
#include "vrmath.h"

namespace hvr {

// Where the sheet is, from the pose of the controller that holds it by its
// lower corner. It reaches over toward the other hand, which points at it, and
// leans back so it faces you with your forearm level.
inline Screen held_map(const Mat4& hand, Vec3 palm, bool left_hand, float width, float aspect) {
    constexpr float kLean = 0.7f;    // radians, back from upright
    constexpr float kGrip = 0.03f;   // the fist covers this much of the edges
    Screen s;
    s.width = width;
    s.height = width / (aspect > 0.1f ? aspect : 16.0f / 9.0f);
    s.posed = true;
    const float side = left_hand ? 1.0f : -1.0f;
    s.pose = hand * translation(palm) * rotation_x(-kLean) *
             translation({side * (s.width * 0.5f - kGrip), s.height * 0.5f - kGrip, 0});
    // The same place without the lean, for what only knows upright screens.
    s.center = position_of(s.pose);
    const Vec3 back = transform_direction(s.pose, {0, 0, 1});
    s.yaw = std::atan2(back.x, back.z);
    return s;
}

// Whether the full screen Hytale shows is its map: the map's squares are drawn
// just before the page that shows them, and no other page has any.
struct MapWatch {
    bool open = false;

    // Once a frame: whether a full screen shows, with a cursor on it, and
    // whether squares of the map were drawn.
    bool step(bool page, bool tiles) {
        since_tiles_ = tiles ? 0 : since_tiles_ + (since_tiles_ < kKeep);
        open = page && (open || since_tiles_ < kKeep);
        return open;
    }

private:
    static constexpr int kKeep = 10;  // frames: the cursor can come a moment after the squares
    int since_tiles_ = kKeep;
};

// The lines along the top of the sheet that say what does what: dark ink on
// paper that stays as bright as the map does at night.
inline AmmoPicture draw_map_hints(const std::vector<std::string>& lines) {
    constexpr float kSize = 19, kLine = 26, kPad = 10;
    constexpr ui::Color kInk{38, 24, 14}, kPaper{184, 153, 107};
    float wide = 0;
    for (const std::string& line : lines) wide = std::max(wide, ui::text_width(line, ui::Font::Bold, kSize));
    if (wide <= 0) return {};
    ui::Canvas canvas(wide + 2 * kPad, kLine * static_cast<float>(lines.size()) + 6, 2);
    canvas.fill(-1, -1, wide + 2 * kPad + 2, kLine * static_cast<float>(lines.size()) + 8, kPaper);
    for (size_t i = 0; i < lines.size(); ++i)
        canvas.text(lines[i], kPad + 0.5f * (wide - ui::text_width(lines[i], ui::Font::Bold, kSize)),
                    3 + kLine * (static_cast<float>(i) + 0.5f), ui::Font::Bold, kSize, kInk);
    return canvas.label();
}

}  // namespace hvr
