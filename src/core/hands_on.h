// Using blocks by grabbing them: a door, a chest, a lever, a plant. The server
// plugin finds what each hand is at; this decides which grip grabs it and when
// Hytale's interact key goes down. Platform-free.
#pragma once

#include <cstdint>
#include <cstdio>
#include <string>

#include "vrmath.h"

namespace hvr {

// The plugin's answer, "USE id hands" and two times "x y z": the hands at
// something they can use (1 left + 2 right), and the way Hytale's camera has
// to look to use it, in its own axes.
struct UseAnswer {
    int id = 0, hands = 0;
    Vec3 look[2];
};

inline bool parse_use(const std::string& line, UseAnswer& out) {
    UseAnswer a;
    if (std::sscanf(line.c_str(), "USE %d %d %f %f %f %f %f %f", &a.id, &a.hands, &a.look[0].x, &a.look[0].y,
                    &a.look[0].z, &a.look[1].x, &a.look[1].y, &a.look[1].z) != 8)
        return false;
    for (int hand = 0; hand < 2; ++hand)
        if (!(length(a.look[hand]) > 0.5f)) a.hands &= ~(1 << hand);
    a.hands &= 3;
    out = a;
    return true;
}

// A grip pressed at such a block grabs it: Hytale's camera turns to it, and
// once it's there the interact key is tapped.
struct HandsOn {
    static constexpr uint64_t kFresh = 400;  // ms an answer counts for
    static constexpr int kTap = 4;           // frames the key is down
    static constexpr int kPatience = 12;     // most frames to wait for the camera

    struct Out {
        bool took[2] = {};   // this grip has just grabbed something
        bool came[2] = {};   // this hand has just come to something
    };

    bool holding[2] = {};  // this grip grabbed something: it does nothing else until it's let go
    int hand = -1;         // the hand whose block is being used now, -1 none
    Vec3 look;             // and the way to it, in Hytale's axes

    // down: the grip buttons. free: whether that grip may grab something now.
    // can: you're playing, with nothing else going on.
    Out step(const bool down[2], const bool free[2], bool can, uint64_t now) {
        Out out;
        if (!can) hand = -1;
        for (int h = 0; h < 2; ++h) {
            const bool there = can && free[h] && at(h, now);
            out.came[h] = there && !there_[h];
            there_[h] = there;
            if (there && down[h] && !was_down_[h] && hand < 0) {
                out.took[h] = holding[h] = true;
                hand = h;
                look = answer_.look[h];
                waited_ = tap_ = 0;
            }
            if (!down[h]) holding[h] = false;
            was_down_[h] = down[h];
        }
        return out;
    }

    // Whether that hand could grab something, as of its last step.
    bool touching(int h) const { return there_[h]; }

    // Every frame while a block is being used: whether the key is down.
    // ready: the camera is on it.
    bool press(bool ready) {
        if (hand < 0) return false;
        if (!tap_ && !ready && ++waited_ <= kPatience) return false;
        if (++tap_ >= kTap) hand = -1;
        return true;
    }

    void take(const UseAnswer& a, uint64_t now) {
        answer_ = a;
        answered_at_ = now;
        // You may have moved since you grabbed it. Once the key is down it may look different.
        if (hand >= 0 && !tap_ && (a.hands & (1 << hand))) look = a.look[hand];
    }

    void forget_plugin() { answer_ = {}, hand = -1; }

private:
    bool at(int h, uint64_t now) const {
        return (answer_.hands & (1 << h)) != 0 && now - answered_at_ <= kFresh;
    }

    UseAnswer answer_;
    uint64_t answered_at_ = 0;
    bool was_down_[2] = {}, there_[2] = {};
    int waited_ = 0, tap_ = 0;
};

}  // namespace hvr
