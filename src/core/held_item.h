// An item drawn from its own model in a VR hand: how it sits in the fist, and
// how its parts move (a bow's string following your hand, a crossbow's string
// cocked, food bitten, a gun's hammer). Platform-free.
//
// Everything here is in the hand's item axes, in item units: the middle of the
// fist at the origin, +Y out of the fist on the thumb side (where a blade
// goes), +Z ahead along the forearm (where a crossbow points), +X to your left.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "blocky_model.h"

namespace hvr::held {

// What a mod's author can set for VR in a file beside the model
// (Sword.hytalevr.json beside Sword.blockymodel). See README.
struct VrHints {
    bool has_grip = false;
    Vec3 position;     // the middle of the fist, in the model's own units
    Vec3 rotation;     // degrees about x, y, z, applied in that order
    int rest = -1;     // 1 sits on the hand, 0 goes through the fist, -1 decided from its shape
    float scale = 1;
    // Where your other hand holds it: 1 at second_at, 0 nowhere, -1 decided
    // from its shape. second_long is how long that place is, along the item.
    int second = -1;
    Vec3 second_at;
    float second_long = 0;
    // A bow's string, or where a crossbow is reloaded.
    bool has_spot = false;
    Vec3 spot;
};

struct AnimationRef {
    std::string first_person, third_person;
    float speed = 1;
    bool loop = false;
};

// The plugin's ITEM line.
struct ItemInfo {
    std::string id, kind, model, texture, animation, set;
    float scale = 1;
    std::string cube[6];  // front, back, left, right, top, bottom; empty for none
    bool has_cube = false, has_tint = false;
    bool dual = false;  // one in each hand, like daggers
    float tint[3] = {1, 1, 1};
    std::map<std::string, AnimationRef> animations;
    std::map<std::string, std::string> hashes;  // sha256 of each file, by path
    VrHints vr;

    bool parse(const std::string& text);
    bool drawable() const { return !model.empty() || has_cube; }
};

// A playable animation of the item's own parts.
struct Clip {
    blocky::Animation animation;
    float speed = 1;
    bool loop = false;
    explicit operator bool() const { return !animation.tracks.empty(); }
    float seconds() const { return animation.duration / blocky::kFramesPerSecond / (speed > 0.01f ? speed : 1.0f); }
};

// Hytale's closed hand, half its size and its middle, in its own units.
constexpr Vec3 kFistHalf{5, 7, 6}, kFistMiddle{0, 0, -1};

struct HeldItem {
    ItemInfo info;
    blocky::Model model;  // no parts for a plain block
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;  // top row first
    Clip always, idle, charging, shoot, eat, cocked;

    // Set by settle():
    Mat4 hold;               // the model's axes to the hand's
    Vec3 regrip;             // how far that moved it from where the model's own grip had it
    Vec3 raised;             // and then down through the fist, for a hold higher up a long handle
    bool rests = false;      // sits on or against the hand instead of going through it
    bool aimed = false;      // pointed ahead (a crossbow or gun)
    bool bow = false;        // has a string to draw
    bool glider = false;     // has a bar for each hand
    bool left_grip = false;  // modeled for the left hand
    float reach = 0, tail = 0;  // from the fist to its far end, and to the end behind it
    float fist_top = 7;      // how far the closed hand goes up
    float fist = 1;          // how much bigger the hand must be to close around the handle
    blocky::Bounds bounds;
    // Where your other hand's fist goes, anywhere from one to the other: under
    // the front of something pointed, or where the mod says. Without it, your
    // other hand slides along the handle.
    bool has_second = false;
    Vec3 second_from, second_to;
    Vec3 bore;  // something pointed shoots from here, straight ahead
    // Where your other hand takes a bow's string or reloads a crossbow, when
    // the model or the mod says.
    bool has_spot = false;
    Vec3 spot;

    // Works out how it's held. fist_unit is the size of a unit of the hand in item units.
    void settle(float fist_unit);
};

// How far up Hytale's muzzle flash has to move to come out of the barrel, in
// the item's units. Hytale puts every gun's at one height above the hand.
// 0 for what has no such flash.
float flash_shift(const HeldItem& item);
// Where a drawn bow's arrow lies: on top of the hand that holds the bow, not
// through it. In the item's axes and units.
inline Vec3 arrow_rest(const HeldItem& item) { return {0, item.fist_top + 1, 0}; }

// Which animations of the item's set are for which clip, best first. Only one
// that moves the item's own parts is any use.
std::vector<std::string> clip_names(const ItemInfo& info, const char* clip);

struct ItemState {
    float time = 0;           // seconds, for what always moves
    float charging = -1;      // seconds the attack has been held, negative when it isn't
    float released = -1;      // seconds since it was let go
    float eating = -1;        // seconds into eating
    float cocked = 0;         // 0..1: how far a crossbow's string is back
    bool arrow = true;        // and there's an arrow on it
    float glow = 0;           // 0..1: how much the string of either is lit up
    bool nocked = false;      // your other hand has the bow's string
    float draw = 0;           // 0..1: how far the bow bends
    Vec3 nock;                // where your string hand is, in the hand's item axes
    bool fetched = false;     // that hand has an arrow, not on the string yet
    Vec3 arrow_way{0, 0, 1};  // the way it points then
};

// The item's triangles as it is now, in the hand's item axes.
void pose_item(const HeldItem& item, const ItemState& state, std::vector<blocky::Vertex>& out);

// The bottom of an item a way ahead of the grip, near its middle: false when
// there's nothing there.
bool underside(const std::vector<blocky::Vertex>& mesh, float ahead, float around, float& low);

// Where a glider's bars are, from the item's hold: false without them.
// ahead is the way they run.
bool glider_bars(const HeldItem& item, Vec3& left, Vec3& right, Vec3* ahead = nullptr);
// Puts a glider's bars in your hands: its place from where your hands are,
// turned with them, level as they hold it. unit is meters per item unit.
Mat4 glider_pose(Vec3 left_hand, Vec3 right_hand, Vec3 up, Vec3 left_bar, Vec3 right_bar, float unit);

// A hand's item axes closed around a bar that runs along a direction, the
// forearm coming from as near behind ahead as it can.
Mat4 fist_on_bar(Vec3 bar, Vec3 along, Vec3 ahead);

// The parts that go through the side of a fist closed on the item, for checking.
int parts_through_hand(const HeldItem& item, float fist_unit);

}  // namespace hvr::held
