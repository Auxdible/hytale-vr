// The display on your wrist: health, stamina and the time of day, shown while
// you turn the back of your wrist to your eyes, like a watch. Platform-free.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "ammo_label.h"
#include "glyphs.h"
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

inline AmmoPicture draw_wrist(const WristFace& face) {
    constexpr int kPixel = 6, kIcon = 9, kEdge = 4, kRow = 11;
    struct Color {
        uint8_t r, g, b, a;
    };
    constexpr Color kPanel{16, 19, 26, 235}, kRim{74, 84, 104, 255}, kAlarm{255, 84, 60, 255}, kEmpty{46, 52, 66, 255},
        kText{255, 255, 255, 255}, kRed{232, 62, 62, 255}, kGold{246, 190, 60, 255}, kMoon{178, 200, 240, 255};
    static constexpr uint16_t kHeart[7] = {0x0C6, 0x1EF, 0x1FF, 0x0FE, 0x07C, 0x038, 0x010};
    static constexpr uint16_t kBolt[7] = {0x03C, 0x078, 0x0F0, 0x0FC, 0x038, 0x070, 0x040};
    static constexpr uint16_t kSun[7] = {0x092, 0x07C, 0x0FE, 0x1FF, 0x0FE, 0x07C, 0x092};
    static constexpr uint16_t kNight[7] = {0x078, 0x0E0, 0x1C0, 0x1C0, 0x1C2, 0x0FE, 0x07C};

    AmmoPicture picture;
    if (face.empty()) return picture;
    const std::string health = std::to_string(face.health), stamina = std::to_string(face.stamina);
    const std::string time = face.minutes >= 0 ? clock_text(face.minutes) : "";
    // As wide as three digits whatever they are, so it doesn't twitch.
    const int digits = std::max({17, face.health >= 0 ? text_width(health) : 0, face.stamina >= 0 ? text_width(stamina) : 0});
    const int rows = (face.health >= 0) + (face.stamina >= 0) + (face.minutes >= 0);
    const int columns = kEdge + kIcon + 2 + WristFace::kBar + 2 + digits + kEdge;
    const int height = 2 * kEdge + rows * kRow - (kRow - kGlyphRows);
    std::vector<Color> cells(static_cast<size_t>(columns * height), kPanel);
    const auto cell = [&](int x, int y) -> Color& { return cells[static_cast<size_t>(y * columns + x)]; };
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < columns; ++x) {
            const int in = std::min({x, y, columns - 1 - x, height - 1 - y});
            if (in == 0) cell(x, y) = face.low() ? kAlarm : kRim;
        }
    for (int x : {0, columns - 1})
        for (int y : {0, height - 1}) cell(x, y) = {0, 0, 0, 0};

    int top = kEdge;
    const auto icon = [&](const uint16_t (&bits)[7], Color color) {
        for (int y = 0; y < 7; ++y)
            for (int x = 0; x < kIcon; ++x)
                if (bits[y] >> (kIcon - 1 - x) & 1) cell(kEdge + x, top + y) = color;
    };
    const auto write = [&](const std::string& text, int left, Color color) {
        for (char c : text) {
            const Glyph* g = glyph(c);
            if (!g) continue;
            for (int y = 0; y < kGlyphRows; ++y)
                for (int x = 0; x < g->width; ++x)
                    if (g->rows[y] >> (g->width - 1 - x) & 1) cell(left + x, top + y) = color;
            left += g->width + 1;
        }
    };
    const int bar = kEdge + kIcon + 2, right = columns - kEdge;
    const auto level = [&](int filled, const std::string& number, Color color) {
        for (int y = 1; y < 6; ++y)
            for (int x = 0; x < WristFace::kBar; ++x) cell(bar + x, top + y) = x < filled ? color : kEmpty;
        write(number, right - text_width(number), kText);
        top += kRow;
    };
    if (face.health >= 0) {
        icon(kHeart, kRed);
        level(face.health_bar, health, kRed);
    }
    if (face.stamina >= 0) {
        icon(kBolt, kGold);
        level(face.stamina_bar, stamina, kGold);
    }
    if (face.minutes >= 0) {
        // Hytale's sun is up for 60% of the day, around noon.
        const bool day = face.minutes >= 4 * 60 + 50 && face.minutes < 19 * 60 + 10;
        icon(day ? kSun : kNight, day ? kGold : kMoon);
        write(time, bar, kText);
    }

    picture.width = columns * kPixel;
    picture.height = height * kPixel;
    picture.rgba.resize(static_cast<size_t>(picture.width * picture.height * 4));
    for (int y = 0; y < picture.height; ++y)
        for (int x = 0; x < picture.width; ++x) {
            const Color& c = cell(x / kPixel, height - 1 - y / kPixel);
            uint8_t* out = &picture.rgba[static_cast<size_t>((y * picture.width + x) * 4)];
            out[0] = static_cast<uint8_t>(c.r * c.a / 255), out[1] = static_cast<uint8_t>(c.g * c.a / 255);
            out[2] = static_cast<uint8_t>(c.b * c.a / 255), out[3] = c.a;
        }
    return picture;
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
