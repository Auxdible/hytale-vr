// Platform-free logic for feeling a hit: turns the health the plugin reports
// into how hard the controllers buzz.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace hvr {

struct DamageBuzz {
    static constexpr float kIgnore = 0.01f;    // of max health: hunger or poison ticking away
    static constexpr float kFull = 0.3f;       // a hit this big buzzes at full strength
    static constexpr uint64_t kApart = 250;    // ms between buzzes at least
    static constexpr uint64_t kForget = 1500;  // ms without a reading before starting over

    bool known = false;
    float last = 0, last_max = 0;
    uint64_t read_at = 0;
    uint64_t buzzed_at = 0;
    bool buzzed = false;
    float waiting = 0;  // lost since the last buzz, for the next one

    // Call with every answer from the plugin; health below 0 or max at 0 is
    // an answer without health (an older plugin, or no character). Returns
    // how hard to buzz, 0 (not at all) to 1.
    float step(float health, float max, uint64_t now) {
        if (!(health >= 0) || !(max > 0)) {
            known = false;
            waiting = 0;
            return 0;
        }
        health = std::min(health, max);
        // Another max is armor or an effect coming or going, which moves
        // health along with it, so that reading only sets where to count from.
        const bool fresh = !known || now - read_at > kForget || std::fabs(max - last_max) > 0.02f;
        const float lost = fresh ? 0.0f : (last - health) / max;
        known = true;
        last = health;
        last_max = max;
        read_at = now;
        if (fresh) waiting = 0;
        if (lost > kIgnore) waiting += lost;
        if (waiting <= 0 || (buzzed && now - buzzed_at < kApart)) return 0;
        const float strength = std::clamp(0.2f + 0.8f * waiting / kFull, 0.0f, 1.0f);
        waiting = 0;
        buzzed = true;
        buzzed_at = now;
        return strength;
    }
};

}  // namespace hvr
