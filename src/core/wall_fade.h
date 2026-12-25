// Platform-free timing for the fade to black when your head goes into a block.
#pragma once

#include <algorithm>
#include <cstdint>

namespace hvr {

// Your head can go where Hytale's camera can't: into a block, or out the other
// side of a wall. Only the server plugin knows the blocks, so this decides when
// to ask it, how long its answer counts, and how dark the view is.
struct WallFade {
    // World units your head must be from Hytale's camera before it's worth
    // asking. The steady view alone moves it 0.12 (kSteadyReach). It stops a
    // little nearer than it starts, so sitting right at the edge can't flicker.
    static constexpr float kStart = 0.14f, kStop = 0.11f;
    static constexpr uint64_t kAskEvery = 100;  // milliseconds
    static constexpr uint64_t kForget = 500;    // an answer older than this says nothing about now
    static constexpr float kEase = 0.12f;       // seconds from clear to black, and back

    // Near is just outside a block: stay as you were, so a head held at the
    // very edge doesn't blink in and out.
    enum class Answer { Clear, Near, Block };

    bool away = false;     // far enough from Hytale's camera to ask
    bool blocked = false;  // the plugin said your head is in a block
    uint64_t asked_at = 0, answered_at = 0;
    float amount = 0;      // 0 clear .. 1 black

    // Every frame, with how far your head is from Hytale's camera: true when
    // it's time to ask the plugin.
    bool ask(float distance, uint64_t now_ms) {
        away = distance > (away ? kStop : kStart);
        if (!away) blocked = false;
        if (!away || (asked_at && now_ms - asked_at < kAskEvery)) return false;
        asked_at = now_ms;
        return true;
    }

    void answer(Answer said, uint64_t now_ms) {
        if (!away) return;  // your head came back before the answer did
        if (said != Answer::Near) blocked = said == Answer::Block;
        answered_at = now_ms;
    }

    // Every frame: how black the view is now.
    float step(float dt, uint64_t now_ms) {
        if (blocked && now_ms - answered_at > kForget) blocked = false;
        const float by = std::max(dt, 0.0f) / kEase;
        amount = std::clamp(amount + (blocked ? by : -by), 0.0f, 1.0f);
        return amount;
    }
};

}  // namespace hvr
