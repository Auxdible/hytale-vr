// Platform-free logic for typing with SteamVR's keyboard: what its events
// mean, the order they reach Hytale in, when the controllers play again, and
// where the keyboard floats.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <deque>
#include <string>
#include <utility>
#include <vector>

#include "vrmath.h"

namespace hvr {

// One thing to type: text, or a key to tap (an SDL scancode).
struct TypeStep {
    std::string text;
    int key = 0;
    int wait = 0;  // frames to hold back first, while Hytale opens what it goes in
};

namespace type_key {
constexpr int Return = 40, Escape = 41, Backspace = 42, Tab = 43;
constexpr int Home = 74, Delete = 76, End = 77, Right = 79, Left = 80, Down = 81, Up = 82;
}  // namespace type_key

// Splits what one keyboard event carries. In minimal mode SteamVR sends keys
// as they'd reach a terminal: control characters for Backspace, Enter, Tab
// and Escape, and ANSI sequences for the arrows. The field holds size bytes
// and may fill all of them without a terminator.
inline std::vector<TypeStep> split_char_input(const char* bytes, size_t size) {
    size_t n = 0;
    while (n < size && bytes[n]) ++n;
    std::vector<TypeStep> steps;
    std::string text;
    const auto flush = [&] {
        if (!text.empty()) steps.push_back({std::move(text), 0});
        text.clear();
    };
    const auto tap = [&](int key) {
        flush();
        if (key) steps.push_back({{}, key});
    };
    for (size_t i = 0; i < n;) {
        const unsigned char c = static_cast<unsigned char>(bytes[i]);
        if (c == 0x1B && i + 1 < n && (bytes[i + 1] == '[' || bytes[i + 1] == 'O')) {
            // Numbers come before the letter that ends the sequence. One we
            // don't know is dropped whole, so its letters aren't typed.
            size_t end = i + 2;
            int number = 0;
            bool first = true;
            while (end < n && (bytes[end] < 0x40 || bytes[end] > 0x7E)) {
                if (bytes[end] < '0' || bytes[end] > '9') first = false;
                else if (first) number = number * 10 + (bytes[end] - '0');
                ++end;
            }
            int key = 0;
            switch (end < n ? bytes[end] : 0) {
                case 'A': key = type_key::Up; break;
                case 'B': key = type_key::Down; break;
                case 'C': key = type_key::Right; break;
                case 'D': key = type_key::Left; break;
                case 'H': key = type_key::Home; break;
                case 'F': key = type_key::End; break;
                case '~': key = number == 3 ? type_key::Delete : 0; break;
                default: break;
            }
            tap(key);
            i = end < n ? end + 1 : n;
        } else if (c < 0x20 || c == 0x7F) {
            if (c == '\r' && i + 1 < n && bytes[i + 1] == '\n') ++i;  // one Enter, not two
            tap(c == '\b' || c == 0x7F     ? type_key::Backspace
                : c == '\n' || c == '\r'   ? type_key::Return
                : c == '\t'                ? type_key::Tab
                : c == 0x1B                ? type_key::Escape
                                           : 0);
            ++i;
        } else {
            // A whole UTF-8 character. One cut off by the end of the field is
            // dropped: Hytale should only ever see valid text.
            const size_t length = c < 0x80 ? 1 : c < 0xC0 ? 0 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : c < 0xF8 ? 4 : 0;
            bool whole = length > 0 && i + length <= n;
            for (size_t k = 1; whole && k < length; ++k)
                whole = (static_cast<unsigned char>(bytes[i + k]) & 0xC0) == 0x80;
            if (whole) text.append(bytes + i, length);
            i += whole ? length : 1;
        }
    }
    flush();
    return steps;
}

// Plays the steps into Hytale in order. A key stays down for a couple of
// frames and up for one, for anything in Hytale that looks at the key's state
// each frame, and whatever was typed after it waits.
struct TypeQueue {
    static constexpr int kHoldFrames = 2;

    std::deque<TypeStep> waiting;
    int held = 0;  // the key that's down
    int frames = 0;

    void add(TypeStep step) { waiting.push_back(std::move(step)); }

    // Call every frame. send_text(const std::string&), send_key(int, bool down).
    template <typename Text, typename Key>
    void step(Text&& send_text, Key&& send_key) {
        if (held) {
            if (--frames > 0) return;
            send_key(held, false);
            held = 0;
            return;
        }
        while (!waiting.empty() && !held) {
            if (waiting.front().wait > 0) {
                --waiting.front().wait;
                return;
            }
            const TypeStep next = std::move(waiting.front());
            waiting.pop_front();
            if (next.key) {
                send_key(next.key, true);
                held = next.key;
                frames = kHoldFrames;
            } else {
                send_text(next.text);
            }
        }
    }

    // Drops what's left and lets go of the key.
    template <typename Key>
    void clear(Key&& send_key) {
        waiting.clear();
        if (held) send_key(held, false);
        held = 0;
    }
};

// Whether the keyboard is up, and with it whether the controllers are kept
// from Hytale.
struct TypingMode {
    // Pushing the walking stick this long closes it, so an unheard "closed"
    // event can't leave you standing there: you'd try to walk.
    static constexpr float kWalkOut = 1.5f;

    bool up = false;
    bool chat = false;          // opened with Hytale's chat, so sending or leaving that ends it
    bool letting_go = false;    // closed (or failed to open); buttons still held don't count yet
    float walking = 0;

    struct Out {
        bool close = false;  // take the keyboard down
        bool muted = false;  // the controllers do nothing in Hytale this frame
    };

    void open(bool with_chat) {
        up = true;
        chat = with_chat;
        letting_go = false;
        walking = 0;
    }
    void close() {
        up = chat = false;
        letting_go = true;
    }

    // close_pressed: Back or the stick click went down this frame, or our menu
    // opened. buttons: any button is held. push: how far the stick is, 0..1.
    Out step(bool close_pressed, bool buttons, float push, float dt) {
        Out out;
        if (up) {
            walking = push > 0.7f ? walking + dt : 0;
            out.close = close_pressed || walking >= kWalkOut;
            if (out.close) close();
            out.muted = true;
        } else if (letting_go) {
            // The press that closed it mustn't click or go back in Hytale too.
            letting_go = buttons;
            out.muted = letting_go;
        }
        return out;
    }
};

// SteamVR sends keyboard events to everyone. Ours carry the number we opened
// the keyboard with, or name no overlay when SteamVR leaves that number out.
inline bool our_keyboard_event(unsigned long long user_value, unsigned long long overlay, unsigned long long opened_as) {
    return user_value ? user_value == opened_as : overlay == 0;
}

// Where the keyboard goes: at arm's length toward the screen with the text on
// it, just under that screen's bottom edge as you see it, tipped to face you.
inline Mat4 keyboard_pose(Vec3 head, const Screen& screen) {
    Vec3 to_screen{screen.center.x - head.x, 0, screen.center.z - head.z};
    float away = length(to_screen);
    if (away < 0.3f) {  // standing in the screen: the way it faces
        to_screen = {-std::sin(screen.yaw), 0, -std::cos(screen.yaw)};
        away = 0.3f;
    }
    const Vec3 flat = normalize(to_screen);
    const float distance = std::clamp(away * 0.8f, 0.4f, 0.9f);
    const float edge = (head.y - (screen.center.y - screen.height * 0.5f)) / away * distance;
    const float drop = std::clamp(edge + 0.22f, 0.3f, 0.8f);  // the keyboard's own upper half fits in between
    Vec3 center = head + flat * distance;
    center.y = head.y - drop;
    return translation(center) * rotation_y(std::atan2(-flat.x, -flat.z)) * rotation_x(-std::atan2(drop, distance));
}

}  // namespace hvr
