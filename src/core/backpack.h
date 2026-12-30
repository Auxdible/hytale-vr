// Your inventory as a backpack: it stands open in front of you with everything
// in it as real things in rows of pockets, and your hands take them out, move
// them about and throw them away. The server plugin knows what's in it and
// makes the moves; this decides where the pockets are and what your hands are
// doing there. Signs along its front turn it to the rest of Hytale's inventory
// screen, on a shelf where the bag's rows were: what you can make by hand, your
// memories and, in Creative, every item. A chest you open stands over the bag's
// rows, and a search dims or leaves out what doesn't have the words. Platform-free.
//
// Places here are in the pack's own frame, in meters: the origin at the middle
// of the hotbar's row, over the mouth of the bag, +y up, +z toward you.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "blocky_model.h"
#include "shelf.h"
#include "vrmath.h"

namespace hvr {

// Hytale's numbers for the parts of an inventory.
constexpr int kPackHotbar = -1, kPackBag = -2, kPackArmor = -3, kPackOffhand = -5, kPackUpgrade = -9, kPackChest = 1;
constexpr int kPackShelf = 100;  // ours: a thing on the shelf, not a slot

// What the pack is turned to, the plugin's numbers.
enum PackPage { kBagPage, kCraftPage, kMemoriesPage, kItemsPage, kPackPages };
constexpr int kShelfWide = 6, kShelfRows = 5;  // the plugin sends pages of this many

// The numbers of the signs: the pages from 0, then these.
constexpr size_t kFindMost = 24;  // letters in a search
constexpr int kSignBack = 10, kSignMore = 11, kSignClose = 12, kSignSwap = 13, kSignFind = 14, kSignTabs = 100, kSignActions = 200;

struct PackPlace {
    int section = 0, slot = -1;
    bool operator==(const PackPlace& o) const { return section == o.section && slot == o.slot; }
    bool operator!=(const PackPlace& o) const { return !(*this == o); }
};

struct PackItem {
    int key = 0;  // the number of its look, 0 for an empty pocket
    int count = 0, most = 1;
    int wear = -1;  // how whole it is, 0..99, or -1
    std::string name;
};

struct Pocket {
    PackPlace place;
    Vec3 at;
    Mat4 turn;  // +z out of it, toward you
    PackItem item;
};

class Backpack {
public:
    static constexpr float kPitch = 0.078f;  // from one pocket to the next, at size 1
    static constexpr float kTouch = 0.052f;  // how near a hand is at a pocket, and how much further it stays
    static constexpr float kStay = 0.012f;
    static constexpr float kThrowOut = 0.2f; // let go this far from every pocket, and the bag, it's thrown out
    static constexpr float kPatience = 0.9f; // seconds a move shows before the plugin has said so
    static constexpr float kUnseen = 0.8f;   // seconds a hand may be out of sight with something in it
    static constexpr float kTap = 0.25f;     // a trigger let go sooner sends the stack where it belongs

    struct Hand {
        bool valid = false;
        bool grip = false, trigger = false;  // the buttons, held
        Vec3 tip;                            // where it touches things
    };
    struct Move {
        PackPlace from, to;  // to.slot -1: thrown out
        int count = 0, key = 0;
        int id = 0;
    };
    // What a hand has out of its pocket. It stays in the inventory until it's put somewhere.
    struct Carry {
        PackPlace from;
        int count = 0;  // 0: nothing
        PackItem item;
        bool by_trigger = false;
        float unseen = 0, held = 0;
    };
    // Something for the plugin to do, as it goes after "PACK id ".
    struct Ask {
        int id = 0;
        std::string text;
    };
    struct Out {
        std::vector<Move> moves;
        std::vector<Ask> asks;
        bool over[2] = {}, took[2] = {}, put[2] = {}, back[2] = {}, refused[2] = {}, threw[2] = {};
        bool grabbed_bag[2] = {}, pressed[2] = {};
        bool close = false;
        bool find = false;  // the sign to search was pressed: ask for words
    };

    std::vector<Pocket> pockets;
    std::map<int, std::string> looks;  // the plugin's descriptions, for drawing
    std::map<int, std::string> about;  // what there is to read about each, lines apart by tabs
    std::string bag;                   // and of the pack itself
    Shelf shelf;                       // what stands in place of the bag's rows, on another page than the bag's
    std::vector<ShelfSign> signs;
    int over_sign[2] = {-1, -1};
    Vec3 panel_at;                     // where the panel goes: its middle, or in the bag its lower edge
    Mat4 panel_turn;
    int active = -1;                   // the hotbar's slot in your hand
    bool known = false, refused = false;  // the plugin has said what's in it, or that you may not
    Carry carry[2];
    int over[2] = {-1, -1};            // the pocket each hand is at
    bool holding_bag[2] = {};
    uint64_t layout = 0;               // changes with where the pockets are
    std::string search;                // only what has these words in its name

    // While words are typed, and with "" to see everything again. What the
    // plugin has to be told of it goes in asks.
    void find(const std::string& words, int& next_id, std::vector<Ask>& asks) {
        const std::string before = search;
        search = words.substr(0, std::min(words.size(), kFindMost));
        if (search == before) return;
        lay_out();
        asks.push_back({++next_id, "find " + search});
    }
    // Whether a name has every word that's looked for, in any order.
    bool found(const std::string& name) const {
        const std::string in = lower_case(name), words = lower_case(search);
        for (size_t from = 0; from < words.size();) {
            const size_t to = std::min(words.find(' ', from), words.size());
            if (in.find(words.substr(from, to - from)) == std::string::npos) return false;
            from = to + 1;
        }
        return true;
    }
    bool chest_open() const { return chest_ > 0; }

    float size() const { return size_; }
    void set_size(float size) {
        if (std::fabs(size - size_) < 1e-4f) return;
        size_ = size;
        lay_out();
    }

    // Asks for everything anew. id: the open message's, which the plugin repeats.
    void forget(int id = 0) {
        const float size = size_;
        const uint64_t layout_before = layout;
        *this = Backpack{};
        size_ = size;
        layout = layout_before + 1;
        opening_ = id;
    }

    // A PACK line from the plugin. False for anything else.
    bool take(const std::string& line) {
        if (line.rfind("PACK ", 0) != 0) return false;
        const char* rest = line.c_str() + 5;
        int v[7] = {}, used = 0;
        if (std::sscanf(rest, "open %d", &v[0]) == 1) {
            if (v[0] == opening_) opened_ = true;
        } else if (line == "PACK none") {
            refused = true;
        } else if (!opened_) {
            // Of the last time it was open.
        } else if (line.rfind("PACK bag ", 0) == 0) {
            bag = line.substr(9);
        } else if (std::sscanf(rest, "look %d %n", &v[0], &used) == 1 && used > 0) {
            looks[v[0]] = rest + used;
        } else if (std::sscanf(rest, "about %d %n", &v[0], &used) == 1 && used > 0) {
            about[v[0]] = rest + used;
        } else if (std::sscanf(rest, "pages %d", &v[0]) == 1) {
            if (v[0] != pages_) pages_ = v[0], lay_out();
        } else if (shelf.take(rest)) {
            if (line == "PACK shown") lay_out();
        } else if (std::sscanf(rest, "shape %d %d %d %d %d %d %d", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6]) >= 6) {
            for (int i = 0; i < 5; ++i) v[i] = std::clamp(v[i], 0, 90);
            v[6] = std::clamp(v[6], 0, 90);
            active = v[5];
            const bool same = std::equal(v, v + 5, counts_) && v[6] == chest_;
            std::copy(v, v + 5, counts_);
            chest_ = v[6];
            if (!same || pockets.empty()) lay_out();
            known = true;
        } else if (std::sscanf(rest, "slot %d %d %d%n", &v[0], &v[1], &v[2], &used) == 3) {
            PackItem item;
            item.key = v[2];
            if (item.key > 0) {
                const char* more = rest + used;
                used = 0;
                if (std::sscanf(more, "%d %d %d %n", &item.count, &item.most, &item.wear, &used) != 3 || used <= 0) return true;
                item.name = more + used;
            }
            items_[v[0]][v[1]] = item;
            if (Pocket* p = find({v[0], v[1]})) p->item = item;
        } else if (char word[16] = {}; std::sscanf(rest, "done %d %15s", &v[0], word) == 2) {
            const std::string how = word;
            if (v[0] == asked_ && how != "yes") failed_[asked_by_] = true;
            for (size_t i = 0; i < going_.size(); ++i) {
                if (going_[i].move.id != v[0]) continue;
                if (how == "later") {
                    going_[i].left = 0.4f;  // Hytale puts the weapon in your hand away first
                } else {
                    if (how != "yes" && going_[i].hand >= 0) failed_[going_[i].hand] = true;
                    going_.erase(going_.begin() + static_cast<ptrdiff_t>(i));
                }
                break;
            }
        }
        return true;
    }

    Pocket* find(PackPlace place) {
        for (Pocket& p : pockets)
            if (p.place == place) return &p;
        return nullptr;
    }

    // What a pocket shows: what's in it, less what's in your hands, with what's on its way.
    PackItem shown(const Pocket& pocket) const {
        if (pocket.place.section == kPackShelf) {
            const ShelfThing* t = shelf.thing(pocket.place.slot);
            return t && t->key > 0 ? PackItem{t->key, t->count, t->count, -1, t->name} : PackItem{};
        }
        PackItem item = pocket.item;
        for (const Carry& c : carry)
            if (c.count > 0 && c.from == pocket.place) item.count -= c.count;
        for (const Going& g : going_) {
            if (g.move.from == pocket.place) {
                item.count -= g.move.count;
                if (item.count <= 0 && g.back.key) item = g.back;  // swapped
            } else if (g.move.to == pocket.place) {
                if (item.key == g.item.key) item.count = std::min(item.count + g.move.count, item.most);
                else item = g.item, item.count = g.move.count;
            }
        }
        if (item.key == 0 || item.count <= 0) return {};
        return item;
    }

    Out step(const Hand hands[2], int next_id, float dt) {
        Out out;
        for (size_t i = going_.size(); i-- > 0;)
            if ((going_[i].left -= dt) <= 0) going_.erase(going_.begin() + static_cast<ptrdiff_t>(i));
        for (int h = 0; h < 2; ++h) {
            if (failed_[h]) out.refused[h] = true, failed_[h] = false;
            hand(hands[h], h, next_id, dt, out);
        }
        return out;
    }

    // What the panel reads: about what a hand is at, or the shelf itself.
    std::vector<PanelLine> panel() const {
        std::vector<PanelLine> lines;
        if (carry[0].count > 0 || carry[1].count > 0) return lines;
        for (int h = 1; h >= 0; --h) {
            if (over[h] < 0 || over[h] >= static_cast<int>(pockets.size())) continue;
            const Pocket& p = pockets[static_cast<size_t>(over[h])];
            if (p.place.section == kPackShelf) {
                const ShelfThing* t = shelf.thing(p.place.slot);
                if (!t) continue;
                lines = thing_lines(*t, [&](int key) { return look_of(key); });
                if (const auto it = about.find(t->key); it != about.end()) add_text(it->second, PanelLine::Dim, lines);
                return lines;
            }
            const PackItem item = shown(p);
            if (!item.key) continue;
            add_text(item.name, PanelLine::Title, lines, 24);
            if (item.wear >= 0) lines.push_back({"Durability", std::to_string(item.wear) + "%", item.wear < 20 ? PanelLine::Bad : PanelLine::Plain, ""});
            if (const auto it = about.find(item.key); it != about.end()) add_text(it->second, PanelLine::Dim, lines);
            return lines;
        }
        if (shelf.which != kBagPage) add_text(shelf.note, PanelLine::Plain, lines);
        if (!lines.empty()) lines[0].ink = PanelLine::Title, lines[0].text = upper_case(lines[0].text);
        return lines;
    }
    std::string look_of(int key) const {
        const auto it = looks.find(key);
        return it != looks.end() ? it->second : "";
    }

    // What's held down now does nothing until it's let go and pressed again.
    void wait_for_buttons() { was_[0][0] = was_[0][1] = was_[1][0] = was_[1][1] = true; }

    // Lets go of everything, back where it came from.
    void let_go() {
        for (int h = 0; h < 2; ++h) carry[h] = {}, over[h] = over_sign[h] = -1, holding_bag[h] = false, again_[h].stop();
    }

    // Whether a hand is at the bag under the pockets.
    bool at_bag(Vec3 p) const {
        const float k = size_;
        return std::fabs(p.x) < 0.24f * k && p.y < -0.055f * k && p.y > -0.42f * k && std::fabs(p.z + 0.04f * k) < 0.19f * k;
    }

    // The lowest and highest of the pockets, for placing it before you.
    float low() const { return low_; }
    float high() const { return high_; }

private:
    struct Going {
        Move move;
        PackItem item, back;  // what's moved, and what comes back in its place
        float left = kPatience;
        int hand = -1;
    };

    int near_pocket(Vec3 p, float reach) const {
        int best = -1;
        for (size_t i = 0; i < pockets.size(); ++i) {
            const float d = length(p - pockets[i].at);
            if (d < reach) reach = d, best = static_cast<int>(i);
        }
        return best;
    }

    void hand(const Hand& in, int h, int& next_id, float dt, Out& out) {
        const bool pressed[2] = {in.grip && !was_[h][0], in.trigger && !was_[h][1]};
        was_[h][0] = in.grip, was_[h][1] = in.trigger;
        Carry& c = carry[h];
        if (!in.grip) holding_bag[h] = false;
        if (!in.valid) {
            over[h] = over_sign[h] = -1;
            again_[h].stop();
            // Out of the cameras' sight for a moment it keeps what it has.
            if (c.count > 0 && (c.unseen += dt) > kUnseen) c = {}, out.back[h] = true;
            return;
        }
        c.unseen = 0;
        c.held += dt;
        const int before = over[h];
        const int closest = near_pocket(in.tip, kTouch * size_);
        const auto still_at = [&](int i) {
            return i >= 0 && i < static_cast<int>(pockets.size()) &&
                   length(in.tip - pockets[static_cast<size_t>(i)].at) < (kTouch + kStay) * size_;
        };
        // Between two pockets it doesn't flicker from one to the other.
        if (closest >= 0 && still_at(before) &&
            length(in.tip - pockets[static_cast<size_t>(closest)].at) + kStay * size_ >
                length(in.tip - pockets[static_cast<size_t>(before)].at))
            over[h] = before;
        else
            over[h] = closest >= 0 ? closest : still_at(before) ? before : -1;
        const int sign_before = over_sign[h];
        over_sign[h] = holding_bag[h] || c.count > 0 ? -1 : sign_at(signs, in.tip, size_);
        if (holding_bag[h] || over_sign[h] >= 0) over[h] = -1;
        out.over[h] = (over[h] >= 0 && over[h] != before) || (over_sign[h] >= 0 && over_sign[h] != sign_before);
        if (over_sign[h] >= 0) {
            again_[h].stop();
            if (pressed[0] || pressed[1]) press(signs[static_cast<size_t>(over_sign[h])].id, h, next_id, out);
            return;
        }
        Pocket* at = over[h] >= 0 ? &pockets[static_cast<size_t>(over[h])] : nullptr;
        if (at && at->place.section == kPackShelf) {
            if (c.count <= 0) {
                use(at->place.slot, pressed, in.trigger && over[h] == before, h, next_id, dt, out);
                return;
            }
            at = nullptr;  // nothing goes on the shelf
        } else {
            again_[h].stop();
        }

        if (c.count <= 0) {
            if (holding_bag[h] || (!pressed[0] && !pressed[1])) return;
            const PackItem there = at ? shown(*at) : PackItem{};
            // Something on its way here isn't here yet.
            if (at && there.key && there.key == at->item.key && !moving(at->place)) {
                c.from = at->place;
                c.item = there;
                c.by_trigger = !pressed[0];
                c.count = pressed[0] ? there.count : (there.count + 1) / 2;
                c.held = 0;
                out.took[h] = true;
            } else if (!at && pressed[0] && at_bag(in.tip)) {
                holding_bag[h] = true;
                out.grabbed_bag[h] = true;
            }
            return;
        }

        const Pocket* source = find(c.from);
        if (!source || source->item.key != c.item.key || source->item.count < c.count) {
            // It's gone from there: used up, or taken by something else.
            c = {};
            out.back[h] = true;
            return;
        }
        // The other button puts them down one at a time.
        if (pressed[c.by_trigger ? 0 : 1] && at && at->place != c.from) {
            const PackItem there = shown(*at);
            if (c.count > 0 && fits(*at, c.item) && (!there.key || (there.key == c.item.key && there.count < there.most))) {
                go(c, at->place, 1, {}, h, next_id, out);
                out.put[h] = true;
            } else {
                out.refused[h] = true;
            }
            if (c.count <= 0) c = {};
            return;
        }
        if (c.by_trigger ? in.trigger : in.grip) return;

        if (!at) {
            if (near_pocket(in.tip, kThrowOut * size_) >= 0 || at_bag(in.tip)) {
                out.back[h] = true;
            } else {
                go(c, {}, c.count, {}, h, next_id, out);
                out.threw[h] = true;
            }
        } else if (at->place == c.from) {
            out.back[h] = true;
            // Hytale's own shift and click: from the bag to the hotbar or back, armor onto you.
            if (c.by_trigger && c.held < kTap)
                ask("quick " + std::to_string(c.from.section) + " " + std::to_string(c.from.slot) + " " + std::to_string(c.item.key), h,
                    next_id, out);
        } else {
            const PackItem there = shown(*at);
            const bool other = there.key && there.key != c.item.key;
            const bool all = c.count == source->item.count;
            // Only a whole stack trades places, and nothing under one that's still in your other hand.
            if (!fits(*at, c.item) || moving(at->place) || (other && (!all || carried_from(at->place, h))) ||
                (there.key == c.item.key && there.count >= there.most)) {
                out.refused[h] = true;
            } else {
                go(c, at->place, c.count, other ? there : PackItem{}, h, next_id, out);
                out.put[h] = true;
            }
        }
        c = {};
    }

    void ask(const std::string& text, int h, int& next_id, Out& out) {
        out.asks.push_back({++next_id, text});
        asked_ = next_id, asked_by_ = h;
    }

    // A sign was squeezed.
    void press(int id, int h, int& next_id, Out& out) {
        const auto turn_to = [&](int which, int tab, int page) {
            ask("page " + std::to_string(which) + " " + std::to_string(tab) + " " + std::to_string(page), h, next_id, out);
        };
        out.pressed[h] = true;
        if (id >= kSignActions) ask("do " + std::to_string(id - kSignActions), h, next_id, out);
        else if (id >= kSignTabs) turn_to(shelf.which, id - kSignTabs, 0);
        else if (id == kSignBack) turn_to(shelf.which, shelf.tab, (shelf.page + shelf.pages - 1) % shelf.pages);
        else if (id == kSignMore) turn_to(shelf.which, shelf.tab, (shelf.page + 1) % shelf.pages);
        else if (id == kSignClose) out.close = true;
        else if (id == kSignSwap) show_upgrade_ = !show_upgrade_, lay_out();
        else if (id == kSignFind && search.empty()) out.find = true;
        else if (id == kSignFind) find("", next_id, out.asks);
        else if (id != shelf.which) turn_to(id, 0, 0);
    }

    // Makes one of what's on the shelf, more while the trigger is held. In
    // Creative the grip takes a whole stack.
    void use(int slot, const bool pressed[2], bool held, int h, int& next_id, float dt, Out& out) {
        const ShelfThing* t = shelf.thing(slot);
        const bool again = again_[h].step(pressed[1], held, dt);
        if (!t || t->key <= 0 || shelf.which == kMemoriesPage || (!again && !pressed[0])) return;
        if (!t->can) {
            out.refused[h] = pressed[0] || pressed[1];
            again_[h].stop();
            return;
        }
        ask("make " + std::to_string(slot) + " " + (pressed[0] && shelf.which == kItemsPage ? "0 " : "1 ") + std::to_string(t->key), h,
            next_id, out);
        out.pressed[h] = true;
    }

    // Only the plugin knows what each armor pocket takes, but stacks go in none.
    static bool fits(const Pocket& at, const PackItem& item) { return at.place.section != kPackArmor || item.most <= 1; }

    bool moving(PackPlace place) const {
        for (const Going& g : going_)
            if ((g.move.from == place || g.move.to == place) && g.back.key) return true;
        return false;
    }
    bool carried_from(PackPlace place, int but) const {
        const Carry& c = carry[1 - but];
        return c.count > 0 && c.from == place;
    }

    void go(Carry& c, PackPlace to, int count, PackItem back, int h, int& next_id, Out& out) {
        Going g;
        g.move = {c.from, to, count, c.item.key, ++next_id};
        g.item = c.item;
        g.back = back;
        g.hand = h;
        out.moves.push_back(g.move);
        going_.push_back(g);
        c.count -= count;
    }

    // Rows that rise from the bag like seats in a theater, bent around you: the
    // hotbar at the front, the bag's four rows over it, and the backpack
    // upgrade's over those. Armor stands on the left, the off hand's on the right.
    void lay_out() {
        pockets.clear();
        signs.clear();
        ++layout;
        over[0] = over[1] = over_sign[0] = over_sign[1] = -1;
        const float pitch = kPitch * size_, bend = 0.6f;
        const int hotbar = counts_[0], storage = counts_[1], upgrade = counts_[2], offhand = counts_[3], armor = counts_[4];
        Vec3 row{0, 0, 0};
        int rows = 0;
        const auto lean = [&] { return std::max(50.0f - 6.0f * static_cast<float>(rows), 8.0f) * 3.14159265f / 180.0f; };
        const auto put = [&](PackPlace place, float column) {
            const float around = column * pitch / bend;
            Pocket p;
            p.place = place;
            p.turn = rotation_y(-around) * rotation_x(-lean());
            p.at = row + Vec3{bend * std::sin(around), 0, bend * (1 - std::cos(around))};
            if (place.section != kPackShelf) p.item = items_[place.section][place.slot];
            pockets.push_back(p);
        };
        const auto up = [&](float by) {
            row = row + Vec3{0, std::cos(lean()), -std::sin(lean())} * (by * pitch);
            ++rows;
        };
        const auto across = [&](int section, int first, int count, int wide) {
            const int here = std::min(count - first, wide);
            for (int i = 0; i < here; ++i)
                put({section, first + i}, static_cast<float>(i) - 0.5f * static_cast<float>(wide - 1));
        };
        const auto sign = [&](int id, const std::string& text, float x, float wide, float high, bool on) {
            ShelfSign s;
            s.id = id, s.text = text, s.wide = wide, s.high = high, s.on = on;
            s.turn = rotation_y(-x / bend) * rotation_x(-lean());
            s.at = row + Vec3{bend * std::sin(x / bend), 0, bend * (1 - std::cos(x / bend))};
            signs.push_back(s);
        };
        const float sign_high = 0.027f * size_;
        // Rows of signs from here up, the first on top.
        const auto sign_block = [&](const std::vector<int>& ids, const std::vector<std::string>& texts, int on) {
            const std::vector<SignSpot> spots = sign_rows(texts, sign_high, 9 * pitch);
            for (int r = spots.empty() ? -1 : spots.back().row; r >= 0; --r) {
                for (size_t i = 0; i < spots.size(); ++i)
                    if (spots[i].row == r)
                        sign(ids[i], texts[i], spots[i].x, spots[i].wide, spots[i].high, static_cast<int>(i) == on);
                high_ = row.y;
                row = row + Vec3{0, std::cos(lean()), -std::sin(lean())} * (0.44f * pitch);
            }
        };
        // What the pack is turned to, and the way out of it: along its front edge, under the hotbar.
        {
            static constexpr const char* kNames[kPackPages] = {"BAG", "CRAFTING", "MEMORIES", "ALL ITEMS"};
            std::vector<std::string> texts;
            std::vector<int> ids;
            for (int i = 0; i < kPackPages; ++i)
                if (pages_ > 1 && (pages_ >> i & 1)) texts.push_back(kNames[i]), ids.push_back(i);
            texts.push_back(search.empty() ? "SEARCH" : "CLEAR \"" + upper_case(search) + "\""), ids.push_back(kSignFind);
            texts.push_back("CLOSE"), ids.push_back(kSignClose);
            const std::vector<SignSpot> spots = sign_rows(texts, 1.1f * sign_high, 9 * pitch, "B");
            const Vec3 hotbar_row = row;
            row = row - Vec3{0, std::cos(lean()), -std::sin(lean())} * (0.95f * pitch);
            for (size_t i = 0; i < texts.size(); ++i)
                sign(ids[i], texts[i], spots[i].x, spots[i].wide, spots[i].high,
                     ids[i] == shelf.which || (ids[i] == kSignFind && !search.empty()));
            signs.back().key = "B";
            row = hotbar_row;
        }
        const int wide = 9;
        low_ = 0;
        across(kPackHotbar, 0, hotbar, std::max(std::min(hotbar, wide), 1));
        if (shelf.which != kBagPage) {
            up(1.3f);
            if (shelf.pages > 1) {  // under the panel
                const std::string at = std::to_string(shelf.page + 1) + "/" + std::to_string(shelf.pages);
                sign(kSignBack, "PREVIOUS", 2.4f * pitch, sign_width("PREVIOUS", sign_high), sign_high, false);
                sign(kSignMore, "NEXT " + at, 4.2f * pitch, sign_width("NEXT " + at, sign_high), sign_high, false);
            }
            const int things = static_cast<int>(shelf.things.size());
            for (int r = kShelfRows - 1; r >= 0; --r) {
                for (int i = 0; i < kShelfWide && r * kShelfWide + i < things; ++i)
                    put({kPackShelf, r * kShelfWide + i}, static_cast<float>(i) - 4);
                if (r == kShelfRows / 2) {
                    const float x = 3.35f * pitch / bend;
                    panel_turn = rotation_y(-x) * rotation_x(-lean());
                    panel_at = row + Vec3{bend * std::sin(x), 0, bend * (1 - std::cos(x))};
                }
                up(r > 0 ? 1.0f : 0.9f);
            }
            std::vector<std::string> tabs;
            std::vector<int> ids;
            for (const std::string& tab : shelf.tabs) ids.push_back(kSignTabs + static_cast<int>(tabs.size())), tabs.push_back(upper_case(tab));
            sign_block(ids, tabs, shelf.tab);
            return;
        }
        up(1.3f);
        const int bag_rows = (storage + wide - 1) / wide;
        // Hytale's first row is the top one.
        for (int r = std::max({bag_rows, armor, offhand}) - 1; r >= 0; --r) {
            if (r < bag_rows) across(kPackBag, r * wide, storage, wide);
            if (r < armor) put({kPackArmor, r}, -5.3f);
            if (r < offhand) put({kPackOffhand, r}, 5.3f);
            high_ = row.y;
            up(r > 0 ? 1.0f : 1.3f);
        }
        // A chest stands over the bag, in place of the upgrade; a sign puts that there instead.
        const bool chest = chest_ > 0 && !(show_upgrade_ && upgrade > 0);
        const int over_bag = chest ? chest_ : upgrade;
        for (int r = (over_bag + wide - 1) / wide - 1; r >= 0; --r) {
            across(chest ? kPackChest : kPackUpgrade, r * wide, over_bag, wide);
            high_ = row.y;
            up(1.0f);
        }
        row = row - Vec3{0, std::cos(lean()), -std::sin(lean())} * (0.2f * pitch);
        // Hytale's own buttons for its bag, the upgrade and a chest; the numbers are the plugin's.
        std::vector<std::string> texts;
        std::vector<int> ids;
        const auto button = [&](int what, const char* text) { ids.push_back(what), texts.push_back(text); };
        if (storage > 0) button(kSignActions, "SORT BAG");
        if (over_bag > 0) {
            const int first = kSignActions + (chest ? 6 : 2);
            button(kSignActions + (chest ? 5 : 1), chest ? "SORT CHEST" : "SORT UPGRADE");
            button(first, "QUICK STACK"), button(first + 1, "PUT ALL"), button(first + 2, "TAKE ALL");
        }
        if (chest_ > 0 && upgrade > 0) button(kSignSwap, chest ? "SHOW UPGRADE" : "SHOW CHEST");
        if (!texts.empty()) sign_block(ids, texts, -1);
        panel_at = row;
        panel_turn = rotation_x(-lean());
    }

    float size_ = 1, low_ = 0, high_ = 0;
    int counts_[5] = {};
    int chest_ = 0;              // the open chest's slots
    bool show_upgrade_ = false;  // and whether the upgrade shows in its place
    std::map<int, std::map<int, PackItem>> items_;  // by section and slot, on whichever page
    int opening_ = 0;
    int pages_ = 1;  // which pages there are, a bit for each
    int asked_ = -1, asked_by_ = 0;
    HoldRepeat again_[2];
    bool opened_ = false;
    bool was_[2][2] = {{true, true}, {true, true}};  // a button that's down as it opens does nothing
    bool failed_[2] = {};
    std::vector<Going> going_;
};

// The button that opens it: a tap for the backpack, held for Hytale's own
// inventory screen, as it always did where there's no backpack.
struct PackButton {
    static constexpr float kHold = 0.4f;
    struct Out {
        bool toggle = false, key = false;  // Hytale's inventory key is down
    };
    Out step(bool down, bool can, float dt) {
        Out out;
        if (down && !was_) ours_ = can, held_ = 0;
        if (down) held_ += dt;
        out.key = down && (!ours_ || held_ >= kHold);
        out.toggle = !down && was_ && ours_ && can && held_ < kHold;
        was_ = down;
        return out;
    }

private:
    bool was_ = true, ours_ = false;
    float held_ = 0;
};

// Where the pack stands when it opens: at arm's reach the way you face, its
// middle at your chest. Standing space.
inline Mat4 pack_before_you(Vec3 eye, float yaw, float low, float high) {
    const Vec3 ahead{-std::sin(yaw), 0, -std::cos(yaw)};
    return translation(eye + ahead * 0.42f + Vec3{0, -0.30f - 0.5f * (low + high), 0}) * rotation_y(yaw);
}

// The same, carried by a hand that has hold of it: grip is where, in the
// pack's frame. It keeps facing you.
inline Mat4 pack_in_hand(Vec3 hand, Vec3 grip, Vec3 eye, float yaw_before) {
    const Vec3 to = hand - eye;
    const float flat = std::sqrt(to.x * to.x + to.z * to.z);
    const float yaw = flat > 0.12f ? std::atan2(-to.x, -to.z) : yaw_before;
    return translation(hand) * rotation_y(yaw) * translation(grip * -1.0f);
}

// Your hand at the small of your back, where the pack hangs: under the reach
// over your shoulders and between your hips (see on_body and body_place).
inline bool at_pack_on_back(Vec3 at) {
    if (at.z < 0.12f || at.z > 0.5f) return false;
    const float side = std::fabs(at.x);
    return (side < 0.22f && at.y < -0.24f && at.y > -0.38f) || (side < 0.08f && at.y < -0.24f && at.y > -0.65f);
}

// An item in a pocket, from its mesh to the pocket's frame: its broad side
// toward you, a long one from corner to corner, a block turned to show three sides.
inline Mat4 in_pocket(const blocky::Bounds& mesh, float size) {
    constexpr float kDegree = 3.14159265f / 180.0f;
    const Vec3 e = mesh.extent();
    const float most = std::max({e.x, e.y, e.z, 1e-3f}), least = std::min({e.x, e.y, e.z});
    Mat4 turn;
    float room = 1;
    if (least > 0.6f * most) {
        turn = rotation_x(25 * kDegree) * rotation_y(35 * kDegree);
        room = 0.72f;
    } else {
        if (e.z > e.x) turn = rotation_y(90 * kDegree);
        const float across = std::max(e.x, e.z);
        if (std::min(across, e.y) < 0.55f * std::max(across, e.y)) {
            turn = rotation_z((e.y > across ? -45.0f : 45.0f) * kDegree) * turn;
            room = 1.2f;
        }
    }
    const float k = size * room / most;
    return turn * scale({k, k, k}) * translation(mesh.center() * -1.0f);
}

// A picture in a pocket: a block with it on every side, pressed flat toward you.
inline Mat4 flat_in_pocket(const blocky::Bounds& mesh, float size) {
    const Vec3 e = mesh.extent();
    const float k = size / std::max({e.x, e.y, 1e-3f});
    return scale({k, k, 0.02f * k}) * translation(mesh.center() * -1.0f);
}

// The bag under the pockets, from its mesh to the pack's frame. Hytale's
// packs are modeled with their front, the flap and pockets, toward +z: toward you.
inline Mat4 bag_under(const blocky::Bounds& mesh, float size) {
    const Vec3 e = mesh.extent(), middle = mesh.center();
    const float k = 0.40f * size / std::max({e.x, e.y, 1e-3f});
    return translation({0, -0.05f * size, -0.05f * size}) * scale({k, k, k}) *
           translation(Vec3{-middle.x, -mesh.high.y, -middle.z});
}

// --- How the pockets look ---

enum PocketLook { kPlainPocket, kBeltPocket, kHeldPocket, kHeadPocket, kChestPocket, kHandsPocket, kLegsPocket, kOffhandPocket,
                  kPocketLooks };
constexpr int kPocketTexels = 64;

inline int pocket_look(PackPlace place, int active) {
    if (place.section == kPackHotbar) return place.slot == active ? kHeldPocket : kBeltPocket;
    if (place.section == kPackArmor) return kHeadPocket + std::clamp(place.slot, 0, 3);
    return place.section == kPackOffhand ? kOffhandPocket : kPlainPocket;
}

// One tile for each look, side by side: Hytale's slots, with its picture of what
// belongs there (lighter than in Hytale, to be seen from an arm's length) and gold around the one in your hand. Top row first.
inline std::vector<uint8_t> draw_pockets() {
    static constexpr const char* kIcons[kPocketLooks] = {"", "", "", "ArmorSlotIconHead", "ArmorSlotIconChest", "ArmorSlotIconHands",
                                                         "ArmorSlotIconLegs", "UtilitySlotIcon"};
    const std::string folder = "InGame/Pages/Inventory/";
    const float n = kPocketTexels;
    ui::Canvas canvas(n * static_cast<float>(kPocketLooks), n, 1);
    for (int look = 0; look < kPocketLooks; ++look) {
        const float x = n * static_cast<float>(look);
        canvas.fill(x, 0, n, n, ui::kDark);
        if (!canvas.patch(folder + (look == kBeltPocket || look == kHeldPocket ? "Slot" : "SlotDefault"), x, 0, n, n))
            canvas.frame(x, 0, n, n, ui::kPanel, ui::kPanelEdge, 3, 0);
        if (look == kHeldPocket) {
            canvas.fill(x, 0, n, 4, ui::kGold), canvas.fill(x, n - 4, n, 4, ui::kGold);
            canvas.fill(x, 0, 4, n, ui::kGold), canvas.fill(x + n - 4, 0, 4, n, ui::kGold);
        }
        if (*kIcons[look]) canvas.shape(folder + kIcons[look], x + 9, 9, n - 18, n - 18, look == kPocketLooks - 1 ? ui::kText : ui::Color{92, 110, 134});
    }
    return canvas.tile();
}

// Every pocket's square in the pack's frame, for a texture from draw_pockets.
inline void build_pockets(const Backpack& pack, std::vector<blocky::Vertex>& out) {
    out.clear();
    const float half = 0.48f * Backpack::kPitch * pack.size(), back = -0.018f * pack.size();
    for (const Pocket& p : pack.pockets) {
        const float wide = 1.0f / static_cast<float>(kPocketLooks);
        const float left = static_cast<float>(pocket_look(p.place, pack.active)) * wide;
        const auto corner = [&](float x, float y) {
            const Vec3 at = p.at + transform_direction(p.turn, {x * half, y * half, back});
            out.push_back({at.x, at.y, at.z, left + wide * (0.002f + 0.996f * (0.5f + 0.5f * x)), 0.5f - 0.5f * y});
        };
        corner(-1, -1), corner(1, -1), corner(1, 1);
        corner(-1, -1), corner(1, 1), corner(-1, 1);
    }
}

}  // namespace hvr
