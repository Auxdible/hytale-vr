// The turning stick's click: a tap recenters the view, and held down it talks
// to other players for as long as it's held. Platform-free.
#pragma once

namespace hvr {

struct TalkButton {
    static constexpr float kHold = 0.25f;  // seconds before it's talking and not a tap

    struct Out {
        bool recenter = false, talk = false;
    };
    // can_talk: Hytale has a key for it and nothing else needs the click.
    // Without it a press recenters at once, as it always did.
    // taken: the click belongs to something else now, as with the grip held.
    Out step(bool down, bool taken, bool can_talk, float dt) {
        Out out;
        if (taken) {
            mine_ = false;
        } else if (!can_talk) {
            out.recenter = down && !was_;
            mine_ = false;
        } else {
            if (down && !was_) mine_ = true, held_ = 0;
            if (mine_ && down) held_ += dt;
            out.talk = mine_ && down && held_ >= kHold;
            out.recenter = mine_ && !down && was_ && held_ < kHold;
            if (!down) mine_ = false;
        }
        was_ = down;
        return out;
    }

private:
    bool was_ = false, mine_ = false;
    float held_ = 0;
};

}  // namespace hvr
