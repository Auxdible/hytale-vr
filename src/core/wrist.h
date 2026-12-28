// The display on your wrist: health, stamina and the time of day, shown while
// you turn the back of your wrist to your eyes, like a watch. Platform-free.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "ammo_label.h"
#include "held_moves.h"
#include "vrmath.h"

namespace hvr {

// What it says, in the steps it's drawn in, so it's only drawn again when that changes.
struct WristFace {
    static constexpr int kBar = 28;  // steps in a full bar
    int health = -1, stamina = -1;   // numbers, or -1 when the plugin doesn't say
    int health_bar = 0, stamina_bar = 0;
    int minutes = -1;                // since midnight, in tens

    bool empty() const { return health < 0 && stamina < 0 && minutes < 0; }
    bool low() const { return health >= 0 && health_bar * 4 <= kBar; }
    bool operator==(const WristFace&) const = default;
};

inline WristFace wrist_face(const HeldState& held) {
    WristFace face;
    const auto fill = [](float value, float max, int& number, int& bar) {
        if (!(value >= 0) || !(max > 0)) return;
        // The last bit of health still shows.
        number = static_cast<int>(std::ceil(std::min(value, 9999.0f)));
        bar = std::clamp(static_cast<int>(std::ceil(value / max * WristFace::kBar)), 0, WristFace::kBar);
    };
    fill(held.health, held.max_health, face.health, face.health_bar);
    fill(held.stamina, held.max_stamina, face.stamina, face.stamina_bar);
    if (held.minutes >= 0) face.minutes = held.minutes % 1440 / 10 * 10;
    return face;
}

// 870 as "2:30 PM".
inline std::string clock_text(int minutes) {
    const int hour = minutes / 60 % 24, minute = minutes % 60;
    return std::to_string(hour % 12 ? hour % 12 : 12) + (minute < 10 ? ":0" : ":") + std::to_string(minute) +
           (hour < 12 ? " AM" : " PM");
}

// On Hytale's own bars: its heart, its stamina's bolt, and a sun or moon beside the time.
inline AmmoPicture draw_wrist(const WristFace& face) {
    using ui::Color;
    if (face.empty()) return {};
    constexpr float kPad = 13, kIcon = 28, kBar = 96, kGap = 7, kRow = 32, kSize = 24, kScale = 2;
    const std::string health = std::to_string(face.health), stamina = std::to_string(face.stamina);
    const auto width_of = [](const std::string& text) { return ui::text_width(text, ui::Font::Bold, kSize); };
    // As wide as three digits whatever they are, so it doesn't twitch.
    const float digits = std::max({width_of("000"), face.health >= 0 ? width_of(health) : 0, face.stamina >= 0 ? width_of(stamina) : 0});
    const int rows = (face.health >= 0) + (face.stamina >= 0) + (face.minutes >= 0);
    const float wide = 2 * kPad + kIcon + kBar + 2 * kGap + digits, high = 2 * kPad - 6 + static_cast<float>(rows) * kRow;
    ui::Canvas canvas(wide, high, kScale);
    canvas.frame(0, 0, wide, high, {ui::kPanel.r, ui::kPanel.g, ui::kPanel.b, 240}, face.low() ? Color{255, 84, 60} : ui::kButtonEdge, 2.5f, 7);

    const float bar = kPad + kIcon + kGap;
    float at = kPad - 3 + 0.5f * kRow;  // the middle of this row
    const auto icon = [&](const char* name, float size, Color plain) {
        const float middle = kPad + 0.5f * kIcon;
        if (!canvas.patch(name, middle - 0.5f * size, at - 0.5f * size, size, size)) canvas.disc(middle, at, 8, plain);
    };
    const auto level = [&](int filled, const std::string& number, const char* back, const char* full, float thick, Color plain) {
        const float part = kBar * static_cast<float>(filled) / WristFace::kBar;
        if (!canvas.patch(back, bar - 2, at - 0.5f * thick - 2, kBar + 4, thick + 4, 10, 0))
            canvas.fill(bar - 2, at - 0.5f * thick - 2, kBar + 4, thick + 4, ui::kDark);
        if (part > 0 && !canvas.bar(full, bar, at - 0.5f * thick, part, thick, kBar)) canvas.fill(bar, at - 0.5f * thick, part, thick, plain);
        canvas.text(number, wide - kPad - width_of(number), at, ui::Font::Bold, kSize, ui::kWhite);
        at += kRow;
    };
    if (face.health >= 0) {
        icon("InGame/Hud/Health/HealthIcon", 26, {216, 61, 61});
        level(face.health_bar, health, "InGame/Hud/Health/HealthBackground", "InGame/Hud/Health/HealthBarFill", 14, {216, 61, 61});
    }
    if (face.stamina >= 0) {
        icon("InGame/Pages/Inventory/CharacterPanelStatIconStamina", 46, {228, 175, 74});
        level(face.stamina_bar, stamina, "InGame/Hud/Stamina/StaminaBackground", "InGame/Hud/Stamina/StaminaBar", 11, {228, 175, 74});
    }
    if (face.minutes >= 0) {
        // Hytale's sun is up for 60% of the day, around noon.
        const bool day = face.minutes >= 4 * 60 + 50 && face.minutes < 19 * 60 + 10;
        const float middle = kPad + 0.5f * kIcon;
        if (day) {
            for (int i = 0; i < 8; ++i) canvas.disc(middle + 11 * std::cos(0.7854f * static_cast<float>(i)), at + 11 * std::sin(0.7854f * static_cast<float>(i)), 1.8f, ui::kGold);
            canvas.disc(middle, at, 7, {255, 233, 138});
        } else {
            canvas.moon(middle, at, 10, {178, 200, 240});
        }
        canvas.text(clock_text(face.minutes), bar, at, ui::Font::Bold, kSize, ui::kText);
    }
    return canvas.label();
}

// The back of the wrist and the way it faces, from the palm's frame: thumb up
// (+y), arm back along +z, the left hand's palm facing right. unit is meters
// per unit of the character's model.
struct WristSpot {
    Vec3 at, out;
};
inline WristSpot wrist_spot(const Mat4& palm, bool left_hand, float unit) {
    const float side = left_hand ? -1.0f : 1.0f;
    return {transform_point(palm, {side * (5 * unit + 0.01f), 0, 7 * unit}),
            normalize(transform_direction(palm, {side, 0, 0}))};
}

// Whether you're looking at it. It takes a clear look to come up, and less to stay.
struct WristLook {
    bool on = false;
    float waited = 0;  // seconds you've looked while it isn't up
    float shown = 0;   // 0..1, eased

    // may: nothing else wants that hand or that place in your view.
    float step(const WristSpot& wrist, const Mat4& head, bool may, float dt) {
        const Vec3 to_eye = position_of(head) - wrist.at;
        const float away = length(to_eye);
        const float faces = away > 0.05f ? dot(wrist.out, to_eye) / away : -1.0f;
        const float gaze = away > 0.05f ? -dot(transform_direction(head, {0, 0, -1}), to_eye) / away : -1.0f;
        const bool looking = may && away < 0.9f && faces > (on ? 0.4f : 0.64f) && gaze > (on ? 0.64f : 0.8f);
        waited = looking ? waited + dt : 0;
        on = looking && (on || waited > 0.12f);
        if (!may) shown = 0;
        shown = std::clamp(shown + (on ? dt : -dt) / 0.12f, 0.0f, 1.0f);
        return shown;
    }
};

// Where it goes: on the wrist, turned to face you and upright in your view.
// Level with the ground, it would look askew to a head bent over it.
inline Mat4 wrist_place(const WristSpot& wrist, const Mat4& head, float width, const AmmoPicture& picture) {
    const float height = width * static_cast<float>(picture.height) / static_cast<float>(std::max(picture.width, 1));
    const Vec3 back = normalize(position_of(head) - wrist.at);
    const Vec3 side = normalize(cross(transform_direction(head, {0, 1, 0}), back));
    const Vec3 columns[4] = {side, cross(back, side), back, wrist.at};
    Mat4 m;
    for (int c = 0; c < 4; ++c) m.at(0, c) = columns[c].x, m.at(1, c) = columns[c].y, m.at(2, c) = columns[c].z;
    return m * scale({width, height, 1});
}

// Whether a panel (a unit quad scaled to size) is in the way of the display, or
// about to be, seen from your eye. The hotbar floats right over the same hand.
inline bool in_the_way(const Mat4& panel, const Mat4& display, Vec3 eye) {
    constexpr float kRoom = 0.02f;  // meters
    const Vec3 at = position_of(display), x = transform_direction(display, {1, 0, 0}), y = transform_direction(display, {0, 1, 0});
    const Vec3 right = normalize(x), up = normalize(y), back = normalize(eye - at);
    float left = 1e9f, most = -1e9f, low = 1e9f, high = -1e9f;
    for (float u : {-0.5f, 0.5f})
        for (float v : {-0.5f, 0.5f}) {
            const Vec3 way = transform_point(panel, {u, v, 0}) - eye;
            const float toward = -dot(way, back);
            if (toward < 0.02f) return false;  // beside or behind your eye
            const Vec3 seen = eye + way * (length(eye - at) / toward) - at;
            left = std::min(left, dot(seen, right)), most = std::max(most, dot(seen, right));
            low = std::min(low, dot(seen, up)), high = std::max(high, dot(seen, up));
        }
    const float across = length(x) * 0.5f + kRoom, along = length(y) * 0.5f + kRoom;
    return left < across && most > -across && low < along && high > -along;
}

}  // namespace hvr
