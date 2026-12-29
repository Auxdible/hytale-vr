#include "held_item.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "../../third_party/nlohmann/json.hpp"

namespace hvr::held {
namespace {

using json = nlohmann::json;
using blocky::Bounds;
using blocky::Part;
using blocky::Pose;

const json& member(const json& object, const char* key) {
    static const json none;
    if (!object.is_object()) return none;
    const auto it = object.find(key);
    return it == object.end() ? none : *it;
}
std::string text(const json& object, const char* key) {
    const json& value = member(object, key);
    return value.is_string() ? value.get<std::string>() : std::string();
}
float number(const json& object, const char* key, float fallback) {
    const json& value = member(object, key);
    return value.is_number() ? value.get<float>() : fallback;
}
bool triple(const json& list, Vec3& out) {
    if (!list.is_array() || list.size() != 3) return false;
    for (const json& v : list)
        if (!v.is_number()) return false;
    out = {list[0].get<float>(), list[1].get<float>(), list[2].get<float>()};
    return true;
}

bool contains(const std::string& text, const char* word) { return text.find(word) != std::string::npos; }
bool is_attachment(const Part& part) { return part.parent < 0 && contains(part.name, "-Attachment"); }

// How far a part reaches along its own axes. A sheet has no thickness, along
// whichever axis it faces.
Vec3 reach_of(const Part& part) {
    const float x = part.size.x * part.stretch.x, y = part.size.y * part.stretch.y;
    if (part.shape != Part::Shape::Quad) return {x, y, part.size.z * part.stretch.z};
    return part.normal_axis == 'X' ? Vec3{0, y, x} : part.normal_axis == 'Y' ? Vec3{x, 0, y} : Vec3{x, y, 0};
}

// A part's box after m, as bounds along the axes.
Bounds part_bounds(const Part& part, const Mat4& m) {
    Bounds b;
    const Vec3 h = reach_of(part) * 0.5f;
    for (int c = 0; c < 8; ++c)
        b.add(transform_point(m, part.offset + Vec3{c & 1 ? h.x : -h.x, c & 2 ? h.y : -h.y, c & 4 ? h.z : -h.z}));
    return b;
}

struct Fist {
    Vec3 low, high;
};
Fist fist_box(float unit) { return {(kFistMiddle - kFistHalf) * unit, (kFistMiddle + kFistHalf) * unit}; }

// Whether a part goes through the sides of the closed hand (anywhere but its
// top and bottom, where a handle comes out), by more than a sliver.
bool through_side(const Bounds& b, const Fist& f) {
    constexpr float sliver = 0.75f;
    const bool touches = b.low.x < f.high.x - sliver && b.high.x > f.low.x + sliver && b.low.y < f.high.y - sliver &&
                         b.high.y > f.low.y + sliver && b.low.z < f.high.z - sliver && b.high.z > f.low.z + sliver;
    return touches && (b.low.x < f.low.x - sliver || b.high.x > f.high.x + sliver || b.low.z < f.low.z - sliver ||
                       b.high.z > f.high.z + sliver);
}

template <class Each>
void each_part(const HeldItem& item, const std::vector<Mat4>& frames, Each each) {
    for (size_t i = 0; i < item.model.parts.size(); ++i) {
        const Part& part = item.model.parts[i];
        // Thin sheets (leaves, cloth, glints) may brush a hand.
        if (part.shape == Part::Shape::Box && part.visible) each(part_bounds(part, item.hold * frames[i]));
    }
}

// The boxes you can see, and with sheets the thin ones too (a skewer's stick is
// one, but so are leaves and cloth). Each is cut in cells per side, as the
// bounds of a whole slanted box reach well past it.
std::vector<Bounds> shown_parts(const HeldItem& item, const std::vector<Mat4>& frames, bool sheets, int cells) {
    std::vector<Bounds> all;
    for (size_t i = 0; i < item.model.parts.size(); ++i) {
        const Part& part = item.model.parts[i];
        const bool sheet = part.shape == Part::Shape::Quad;
        if (!part.visible || !(part.shape == Part::Shape::Box || (sheets && sheet))) continue;
        Part cell = part;
        const float n = static_cast<float>(cells);
        const Vec3 whole = reach_of(part);
        cell.size = part.size * (1 / n);
        const auto at = [&](int c, float size) { return ((static_cast<float>(c) + 0.5f) / n - 0.5f) * size; };
        for (int x = 0; x < cells; ++x)
            for (int y = 0; y < cells; ++y)
                for (int z = 0; z < cells; ++z) {
                    // Once through a sheet is enough.
                    if (sheet && (part.normal_axis == 'X' ? x : part.normal_axis == 'Y' ? y : z) > 0) continue;
                    cell.offset = part.offset + Vec3{at(x, whole.x), at(y, whole.y), at(z, whole.z)};
                    all.push_back(part_bounds(cell, item.hold * frames[i]));
                }
    }
    return all;
}

void shift(Mat4& m, Vec3 by) { m = translation(by) * m; }

// How far apart two spans are, or below 0 how far they overlap.
float apart(float low, float high, float other_low, float other_high) {
    return std::max(low - other_high, other_low - high);
}

// The stick, bone or stem at the bottom of an item, to hold it by: null
// without one that a fist fits around.
const Bounds* stem_of(const std::vector<Bounds>& parts, const Fist& f) {
    // A fist closes around no more (see HeldItem::fist).
    const float thickest = std::min(14.0f, 1.6f * (f.high.x - f.low.x)), tall = f.high.y - f.low.y;
    const auto thick = [](const Bounds& b) { return std::max(b.extent().x, b.extent().z); };
    Bounds all;
    for (const Bounds& b : parts) all.add(b.low), all.add(b.high);
    const float height = all.extent().y;
    const Bounds* best = nullptr;
    for (const Bounds& b : parts) {
        const float long_enough = std::max({1.5f * thick(b), 0.35f * height, 0.8f * tall});
        if (thick(b) > thickest || b.extent().y < long_enough || b.low.y > all.low.y + 0.25f * height) continue;
        // It holds the rest up, so it isn't at one end. That's a fish's tail.
        const Vec3 off = b.center() - all.center();
        if (std::fabs(off.x) > 0.35f * all.extent().x || std::fabs(off.z) > 0.35f * all.extent().z) continue;
        // Nothing wider where the hand goes. A bone's knob may be just under it.
        for (const Bounds& other : parts)
            if (thick(other) > thickest && std::min(other.high.y, b.low.y + tall) - std::max(other.low.y, b.low.y) > 0.4f * tall)
                return nullptr;
        // Two apart are legs, or a bunch.
        if (best && (std::fabs(best->center().x - b.center().x) > 0.5f * thickest ||
                     std::fabs(best->center().z - b.center().z) > 0.5f * thickest))
            return nullptr;
        if (!best || b.extent().y > best->extent().y) best = &b;
    }
    return best;
}

// Whether the hand is already closed around something it can hold.
bool in_fist(const std::vector<Bounds>& parts, const Fist& f) {
    const Vec3 m = (f.low + f.high) * 0.5f;
    for (const Bounds& b : parts)
        if (b.low.x < m.x && b.high.x > m.x && b.low.y < m.y && b.high.y > m.y && b.low.z < m.z + 1 && b.high.z > m.z - 1 &&
            std::max(b.extent().x, b.extent().z) < 14)
            return true;
    return false;
}

// Where the stem goes in the fist: near its lower end, straight through.
Vec3 stem_in_hand(const Bounds& stem, const Fist& f) {
    const Vec3 middle = (f.low + f.high) * 0.5f, at = stem.center();
    if (std::fabs(at.x - middle.x) < f.high.x - middle.x && std::fabs(at.z - middle.z) < f.high.z - middle.z &&
        stem.low.y < middle.y && stem.high.y > middle.y)
        return {};  // it already is
    return {middle.x - at.x, f.low.y - 1.5f - stem.low.y, middle.z - at.z};
}

// How far an item has to move to reach the hand: down onto it, back against
// it, or for a handle sideways. False when it's nowhere near.
bool to_touch(const std::vector<Bounds>& cells, const Fist& f, bool handled, Vec3& by) {
    constexpr float sliver = 0.75f, near_enough = 20;
    const Vec3 middle = (f.low + f.high) * 0.5f;
    by = {};
    float up = 1e9f, ahead = 1e9f, side = 1e9f;
    for (const Bounds& b : cells) {
        const float x = apart(b.low.x, b.high.x, f.low.x, f.high.x), y = apart(b.low.y, b.high.y, f.low.y, f.high.y),
                    z = apart(b.low.z, b.high.z, f.low.z, f.high.z);
        if (x < sliver && y < sliver && z < sliver) return true;  // in the hand or against it
        if (x < -sliver && z < -sliver && b.low.y > middle.y) up = std::min(up, y);
        if (x < -sliver && y < -sliver && b.low.z > middle.z) ahead = std::min(ahead, z);
        if (y < -sliver && z < -sliver && x < std::fabs(side)) side = b.low.x > middle.x ? x : -x;
    }
    if (handled && std::fabs(side) < std::min({up, ahead, near_enough})) by = {-side, 0, 0};
    else if (up <= ahead && up < near_enough) by = {0, -up, 0};
    else if (ahead < near_enough) by = {0, 0, -ahead};
    else return false;
    return true;
}

// What's swung by a long handle: a second hand goes under the first. Clubs are
// Hytale's one-handed maces.
bool long_handled(const ItemInfo& info) {
    if (info.kind != "tool" && info.kind != "farm" && info.kind != "weapon") return false;
    for (const char* set : {"Pickaxe", "Hatchet", "Shovel", "Hoe", "Battleaxe", "Mace"})
        if (info.set == set) return true;
    return info.set.size() >= 3 && info.set.compare(info.set.size() - 3, 3, "Axe") == 0;
}

// The way from the hand up a long handle to where it's held for a swing with
// both hands, 0 when it's there already. It stops short of the head, and
// follows a handle that bends.
Vec3 up_the_handle(const std::vector<Bounds>& cells, const Fist& f) {
    constexpr float part = 0.42f, furthest = 18, thickest = 14, below_head = 2;
    Bounds all;
    for (const Bounds& b : cells) all.add(b.low), all.add(b.high);
    if (all.empty()) return {};
    const float half = (f.high.y - f.low.y) * 0.5f, target = std::min(all.low.y + part * all.extent().y, furthest);
    const auto around = [&](float low, float high) {
        Bounds at;
        for (const Bounds& b : cells)
            if (b.low.y < high && b.high.y > low) at.add(b.low), at.add(b.high);
        return at;
    };
    const Vec3 start = around(-1, 1).center();
    Vec3 up;
    for (float y = 1; y <= target; ++y) {
        const Bounds here = around(y - 1, y + 1), fist = around(y - half, y + half + below_head);
        if (here.empty() || std::max(fist.extent().x, fist.extent().z) > thickest) break;
        const Vec3 aside = here.center() - start;
        up = {aside.x, y, aside.z};
    }
    return up;
}

Bounds biggest(const HeldItem& item, const std::vector<Mat4>& frames) {
    Bounds best;
    float most = -1;
    for (size_t i = 0; i < item.model.parts.size(); ++i) {
        const Part& part = item.model.parts[i];
        if (part.shape == Part::Shape::None || !part.visible) continue;
        const Vec3 e = reach_of(part);
        const float volume = std::max(std::fabs(e.x), 0.1f) * std::max(std::fabs(e.y), 0.1f) * std::max(std::fabs(e.z), 0.1f);
        if (volume > most) most = volume, best = part_bounds(part, item.hold * frames[i]);
    }
    return best;
}

// Stands an item on the hand by its biggest part.
Vec3 on_hand(const Bounds& big, const std::vector<Bounds>& cells, const Fist& f) {
    const Vec3 middle = (f.low + f.high) * 0.5f;
    Vec3 by{middle.x - big.center().x, 0, middle.z - big.center().z};
    float low = big.high.y;
    for (const Bounds& b : cells)
        if (apart(b.low.x + by.x, b.high.x + by.x, f.low.x, f.high.x) < 0 &&
            apart(b.low.z + by.z, b.high.z + by.z, f.low.z, f.high.z) < 0)
            low = std::min(low, b.low.y);
    by.y = f.high.y - low;
    return by;
}

void blend(Pose& pose, const Pose& to, float weight) {
    pose.resize(std::max(pose.size(), to.size()));
    for (size_t i = 0; i < to.size(); ++i) {
        blocky::PartPose& a = pose[i];
        const blocky::PartPose& b = to[i];
        a.move = a.move + (b.move - a.move) * weight;
        a.stretch = a.stretch + (b.stretch - a.stretch) * weight;
        a.turn = blocky::slerp(a.turn, b.turn, weight);
        if (b.visible >= 0 && weight > 0.5f) a.visible = b.visible;
    }
}

void play(const HeldItem& item, const Clip& clip, float seconds, Pose& pose) {
    if (clip) clip.animation.apply(item.model, seconds * blocky::kFramesPerSecond * clip.speed, clip.loop, pose);
}

Mat4 inverse_affine(const Mat4& a) {
    // Rotation, position and a scale per axis.
    Mat4 r;
    for (int c = 0; c < 3; ++c) {
        const float l = a.at(0, c) * a.at(0, c) + a.at(1, c) * a.at(1, c) + a.at(2, c) * a.at(2, c);
        for (int i = 0; i < 3; ++i) r.at(c, i) = l > 1e-9f ? a.at(i, c) / l : 0;
    }
    const Vec3 t = transform_direction(r, position_of(a));
    r.at(0, 3) = -t.x, r.at(1, 3) = -t.y, r.at(2, 3) = -t.z;
    return r;
}

// Puts a part somewhere else, with everything below it.
void move_part(const blocky::Model& model, std::vector<Mat4>& frames, int part, const Mat4& to) {
    const Mat4 change = to * inverse_affine(frames[static_cast<size_t>(part)]);
    for (size_t i = static_cast<size_t>(part); i < frames.size(); ++i)
        if (model.under(static_cast<int>(i), part)) frames[i] = change * frames[i];
}

// The shortest turn from one direction to another.
Mat4 turn_between(Vec3 from, Vec3 to) {
    from = normalize(from), to = normalize(to);
    const float d = dot(from, to);
    if (d < -0.9999f) {
        const Vec3 side = normalize(std::fabs(from.x) < 0.9f ? cross(from, {1, 0, 0}) : cross(from, {0, 1, 0}));
        return blocky::to_matrix({side.x, side.y, side.z, 0});
    }
    const Vec3 c = cross(from, to);
    return blocky::to_matrix(blocky::unit({c.x, c.y, c.z, 1 + d}));
}

const char* const kRopes[2] = {"Rope-Top", "Rope-Bot"};
// A crossbow's.
const char* const kStrings[2] = {"L-String", "R-String"};
constexpr const char* kArrow = "ARROW-PLACEHOLDER";

// The arrow, from where the animation has it on the string: from your fingers
// across the fist that holds the bow, or in your fingers the way it's given.
void draw_arrow(const HeldItem& item, Vec3 nock, const Vec3* points, std::vector<Mat4>& frames) {
    const blocky::Model& model = item.model;
    const Vec3 to = transform_point(inverse_affine(item.hold), nock);
    if (const int arrow = model.find(kArrow); arrow >= 0) {
        const Part& part = model.parts[static_cast<size_t>(arrow)];
        const Mat4& at = frames[static_cast<size_t>(arrow)];
        const Vec3 along = normalize(transform_direction(at, {1, 0, 0}));
        const Vec3 ahead = transform_direction(inverse_affine(item.hold), {0, 0, 1});
        const float side = dot(along, ahead) >= 0 ? 1.0f : -1.0f;
        const float half = std::fabs(part.size.x * part.stretch.x) * 0.5f;
        const Vec3 rest = transform_point(inverse_affine(item.hold), arrow_rest(item));
        Vec3 way = rest - to;
        const float gap = length(way);
        way = gap > 1 ? way * (1 / gap) : along * side;
        if (points) way = normalize(transform_direction(inverse_affine(item.hold), *points));
        // Pulled further than the arrow is long, it's drawn longer rather than falling off the bow.
        const float ahead_of_bow = 6 / std::max(item.info.scale, 0.1f);
        const float stretch = points ? 1.0f : std::max(1.0f, (gap + ahead_of_bow) / std::max(2 * half, 1.0f));
        Mat4 turned = turn_between(along * side, way) * at;
        const Vec3 center = to + way * (half * stretch);
        const Vec3 pivot = center - transform_direction(turned, part.offset) * 1.0f;
        turned.at(0, 3) = pivot.x, turned.at(1, 3) = pivot.y, turned.at(2, 3) = pivot.z;
        turned = turned * scale({stretch, 1, 1});
        move_part(model, frames, arrow, turned);
    }
}

// The string from each limb's tip to your fingers.
void draw_string(const HeldItem& item, Vec3 nock, std::vector<Mat4>& frames) {
    const blocky::Model& model = item.model;
    const Vec3 to = transform_point(inverse_affine(item.hold), nock);
    for (const char* name : kRopes) {
        const int rope = model.find(name);
        if (rope < 0) continue;
        const Part& part = model.parts[static_cast<size_t>(rope)];
        if (part.shape != Part::Shape::Box || std::fabs(part.offset.x) < 1) continue;
        // It runs along its x from its pivot, at the limb's tip.
        const Mat4& at = frames[static_cast<size_t>(rope)];
        const float way = part.offset.x > 0 ? 1.0f : -1.0f;
        const float rest_length = std::fabs(part.offset.x) + std::fabs(part.size.x * part.stretch.x) * 0.5f;
        const Vec3 pivot = position_of(at);
        const Vec3 along = transform_direction(at, {way, 0, 0});
        Mat4 turned = turn_between(along, to - pivot) * at;
        turned.at(0, 3) = pivot.x, turned.at(1, 3) = pivot.y, turned.at(2, 3) = pivot.z;
        move_part(model, frames, rope, turned * scale({length(to - pivot) / rest_length, 1, 1}));
    }
}

}  // namespace

bool ItemInfo::parse(const std::string& line) {
    *this = ItemInfo{};
    const json file = json::parse(line, nullptr, false);
    if (!file.is_object()) return false;
    id = text(file, "id"), kind = text(file, "kind"), model = text(file, "model"), texture = text(file, "texture");
    animation = text(file, "animation"), set = text(file, "set");
    if (const json& both = member(file, "dual"); both.is_boolean()) dual = both.get<bool>();
    scale = number(file, "scale", 1);
    if (!(scale > 0.01f && scale < 100)) scale = 1;
    if (const json& faces = member(file, "cube"); faces.is_array() && faces.size() == 6) {
        for (size_t i = 0; i < 6; ++i) {
            if (faces[i].is_string()) cube[i] = faces[i].get<std::string>();
            has_cube = has_cube || !cube[i].empty();
        }
    }
    if (Vec3 rgb; triple(member(file, "tint"), rgb)) {
        has_tint = true;
        tint[0] = rgb.x / 255, tint[1] = rgb.y / 255, tint[2] = rgb.z / 255;
    }
    if (const json& list = member(file, "anims"); list.is_object()) {
        for (const auto& [name, entry] : list.items()) {
            AnimationRef ref;
            ref.first_person = text(entry, "fp"), ref.third_person = text(entry, "tp");
            ref.speed = number(entry, "speed", 1);
            if (!(ref.speed > 0.01f && ref.speed < 100)) ref.speed = 1;
            const json& loop = member(entry, "loop");
            ref.loop = loop.is_boolean() && loop.get<bool>();
            animations[name] = ref;
        }
    }
    if (const json& list = member(file, "hashes"); list.is_object())
        for (const auto& [path, hash] : list.items())
            if (hash.is_string()) hashes[path] = hash.get<std::string>();
    const json& hints = member(file, "vr");
    const json& grip = member(hints, "Grip");
    vr.has_grip = triple(member(grip, "Position"), vr.position);
    if (triple(member(grip, "Rotation"), vr.rotation)) vr.has_grip = true;
    if (const json& rest = member(hints, "RestsOnHand"); rest.is_boolean()) vr.rest = rest.get<bool>() ? 1 : 0;
    vr.scale = std::clamp(number(hints, "Scale", 1), 0.05f, 20.0f);
    if (const std::string as = text(hints, "Kind"); !as.empty()) kind = as;
    const json& second = member(hints, "SecondHand");
    if (second.is_boolean() && !second.get<bool>()) vr.second = 0;
    if (triple(member(second, "Position"), vr.second_at)) {
        vr.second = 1;
        vr.second_long = std::clamp(number(second, "Length", 0), 0.0f, 500.0f);
    }
    vr.has_spot = triple(member(hints, kind == "bow" ? "StringSpot" : "ReloadSpot"), vr.spot);
    return true;
}

float flash_shift(const HeldItem& item) {
    // Gun_Shoot's particles sit 0.15 blocks up, and turned to face ahead they
    // are 0.08 above that. A block is 64 units.
    constexpr float kFlash = (0.15f + 0.08f) * 64;
    // Guns that throw a hook or a flame have effects of their own.
    const std::string& id = item.info.id;
    const bool shoots = item.info.kind == "gun" && !contains(id, "Hook") && !contains(id, "Flame");
    return shoots ? item.bore.y - kFlash : 0.0f;
}

std::vector<std::string> clip_names(const ItemInfo& info, const char* clip) {
    std::vector<std::string> names;
    const std::string which = clip;
    const auto add = [&](const std::string& name) {
        if (info.animations.count(name) && std::find(names.begin(), names.end(), name) == names.end())
            names.push_back(name);
    };
    const auto add_with = [&](const char* word, const char* without) {
        for (const auto& [name, ref] : info.animations)
            if (contains(name, word) && !(without && contains(name, without))) add(name);
    };
    if (which == "idle") add("Idle");
    if (which == "eat") add("Consume"), add("ConsumeSide");
    if (which == "charging") add("ShootCharging"), add("Drill"), add_with("Charging", nullptr), add_with("Soak", nullptr);
    if (which == "shoot") {
        add("Shoot"), add("ShootCharged"), add_with("Shoot", "Charging"), add_with("Charged", nullptr);
        add_with("Cast", "Charging"), add_with("Throw", "Charging");
    }
    return names;
}

namespace {

// Where your other hand goes on an item, and where a pointed one shoots from.
void find_places(HeldItem& item, float fist_unit, float size) {
    const VrHints& vr = item.info.vr;
    std::vector<blocky::Vertex> mesh;
    pose_item(item, ItemState{}, mesh);
    item.has_second = false;
    item.bore = {0, 0, item.reach};
    if (item.aimed && item.reach > 0) {
        // The barrel's middle, near its front. A gun's sights stand on it a
        // little further back, so only its very front counts. A crossbow's
        // front is its stock and string.
        const float from_z = item.info.kind == "gun" ? item.reach - 1.5f : 0.8f * item.reach;
        std::vector<std::pair<float, float>> spans;  // how high each piece there goes, from low to high
        for (size_t i = 0; i + 2 < mesh.size(); i += 3) {
            const blocky::Vertex *a = &mesh[i], *b = a + 1, *c = a + 2;
            if (std::max({a->z, b->z, c->z}) < from_z || std::max({a->x, b->x, c->x}) < -2 ||
                std::min({a->x, b->x, c->x}) > 2)
                continue;
            spans.push_back({std::min({a->y, b->y, c->y}), std::max({a->y, b->y, c->y})});
        }
        std::sort(spans.begin(), spans.end());
        std::vector<std::pair<float, float>> pieces;  // the spans that touch, as one
        for (const auto& span : spans) {
            if (pieces.empty() || span.first > pieces.back().second) pieces.push_back(span);
            else pieces.back().second = std::max(pieces.back().second, span.second);
        }
        if (!pieces.empty()) {
            // With something hanging under the barrel, the barrel is the much bigger one.
            const auto tall = [](const std::pair<float, float>& p) { return p.second - p.first; };
            std::pair<float, float> barrel = {pieces.front().first, pieces.back().second};
            for (const auto& piece : pieces) {
                bool biggest = true;
                for (const auto& other : pieces) biggest &= &other == &piece || tall(piece) > 1.5f * tall(other);
                if (biggest) barrel = piece;
            }
            item.bore.y = (barrel.first + barrel.second) * 0.5f;
        }
        // Under the front of the stock, about 0.6 of the way out, clear of a
        // magazine or trigger hanging down, and as far as it stays about as
        // high. Not the highest place itself: that's often the bare barrel.
        const auto under = [&](float z, float& y) { return underside(mesh, z, 1.0f, y); };
        const float middle = 0.6f * item.reach, first = 0.45f * item.reach, last = 0.75f * item.reach;
        float highest = -1e30f, best = 0, best_y = 0, y = 0;
        for (float z = first; z <= last; z += 1)
            if (under(z, y)) highest = std::max(highest, y);
        for (float z = first; z <= last; z += 1)
            if (under(z, y) && y > highest - 4.5f && (best <= 0 || std::fabs(z - middle) < std::fabs(best - middle)))
                best = z, best_y = y;
        if (best > 0) {
            float from = best, to = best;
            while (from - 1 >= 0.35f * item.reach && under(from - 1, y) && std::fabs(y - best_y) < 3) from -= 1;
            while (to + 1 <= 0.85f * item.reach && under(to + 1, y) && std::fabs(y - best_y) < 3) to += 1;
            const float below = best_y - kFistHalf.y * fist_unit;
            item.has_second = true;
            item.second_from = {0, below, from}, item.second_to = {0, below, to};
        }
    }
    if (vr.second == 1) {
        const Vec3 at = transform_point(item.hold, vr.second_at), half = item.aimed ? Vec3{0, 0, 1} : Vec3{0, 1, 0};
        item.has_second = true;
        item.second_from = at - half * (vr.second_long * size * 0.5f);
        item.second_to = at + half * (vr.second_long * size * 0.5f);
    }
    item.has_spot = vr.has_spot || item.bow;
    if (vr.has_spot) {
        item.spot = transform_point(item.hold, vr.spot);
    } else if (item.bow) {
        // The middle of the string, between its two halves.
        const std::vector<Mat4> frames = blocky::part_frames(item.model, {});
        item.spot = {};
        for (const char* name : kRopes)
            item.spot = item.spot + position_of(item.hold * frames[static_cast<size_t>(item.model.find(name))]) * 0.5f;
    }
}

}  // namespace

void HeldItem::settle(float fist_unit) {
    const Fist fist_at = fist_box(fist_unit);
    const std::string& kind = info.kind;
    fist_top = fist_at.high.y;
    aimed = kind == "crossbow" || kind == "gun";
    bow = kind == "bow" && model.find(kRopes[0]) >= 0 && model.find(kRopes[1]) >= 0;
    const float size = info.scale * info.vr.scale;
    const Mat4 sized = scale({size, size, size});
    const std::vector<Mat4> frames = blocky::part_frames(model, {});

    // Hytale's models carry their own grip: the first part is the hand's item
    // point, with everything else placed from it.
    int grip = -1;
    for (size_t i = 0; i < model.parts.size() && grip < 0; ++i)
        if (is_attachment(model.parts[i])) grip = static_cast<int>(i);
    const bool authored = grip >= 0 || info.vr.has_grip;
    if (info.vr.has_grip) {
        const float rad = 3.14159265f / 180.0f;
        const Vec3 r = info.vr.rotation;
        hold = sized * rotation_z(r.z * rad) * rotation_y(r.y * rad) * rotation_x(r.x * rad) *
               translation(Vec3{} - info.vr.position);
    } else if (grip >= 0) {
        hold = sized * inverse_affine(frames[static_cast<size_t>(grip)]);
    } else {
        hold = sized;
    }
    left_grip = grip >= 0 && model.parts[static_cast<size_t>(grip)].name.rfind("L-", 0) == 0;

    const auto measure = [&] {
        std::vector<blocky::Vertex> mesh;
        pose_item(*this, ItemState{}, mesh);
        return blocky::bounds_of(mesh);
    };
    const bool handled = kind == "weapon" || kind == "tool" || kind == "spear" || kind == "staff" || kind == "farm" ||
                         kind == "drill" || kind == "shield" || kind == "glider" || kind == "bow" || aimed;
    rests = info.vr.rest >= 0 ? info.vr.rest == 1 : !handled;
    if (handled && authored && info.vr.rest < 0 && !aimed && !bow && kind != "shield" && kind != "glider") {
        // A sack counts as a tool, but no hand closes around one: carry it.
        each_part(*this, frames, [&](const Bounds& b) {
            const Vec3 e = b.extent();
            const float widest = 2 * 1.6f * kFistHalf.x * fist_unit;
            if (b.low.x < 0 && b.high.x > 0 && b.low.y < 0 && b.high.y > 0 && b.low.z < 0 && b.high.z > 0 &&
                e.x > widest && e.z > widest)
                rests = true;
        });
    }
    if (rests || !authored) {
        // Nothing carried on a hand is much bigger than a block in it.
        const Vec3 e = measure().extent();
        const float longest = std::max({e.x, e.y, e.z}), most = authored ? 44.0f : 24.0f;
        if (longest > most) hold = scale(Vec3{1, 1, 1} * (most / longest)) * hold;
    }
    if (!authored) {
        // No grip of its own: a block or rock standing on your hand.
        const Bounds b = measure();
        if (!b.empty())
            shift(hold, {kFistMiddle.x * fist_unit - b.center().x, fist_at.high.y - b.low.y,
                         kFistMiddle.z * fist_unit - b.center().z});
        rests = true;
    } else if (rests && !info.vr.has_grip) {
        // Round things are modeled partly inside Hytale's hand. Move them out,
        // up or ahead, whichever is nearer, until they rest against it. A
        // stick through the fist (a kebab, a bone) stays as it is.
        bool moved = false;
        for (int pass = 0; pass < 4; ++pass) {
            Bounds inside;
            each_part(*this, frames, [&](const Bounds& b) {
                if (through_side(b, fist_at)) inside.add(b.low), inside.add(b.high);
            });
            if (inside.empty()) break;
            const float up = fist_at.high.y - inside.low.y, ahead = fist_at.high.z - inside.low.z;
            shift(hold, up <= ahead ? Vec3{0, up, 0} : Vec3{0, 0, ahead});
            moved = true;
        }
        rests = moved;
    }
    // Some models' own grip leaves them in the air beside the hand: many foods,
    // shelves, trapdoors and signs, and armor in separate pieces. In Hytale you
    // hardly see it, but in VR nothing holds them.
    regrip = raised = {};
    if (!info.vr.has_grip && info.vr.rest < 0 && !aimed && !bow && kind != "glider") {
        const std::vector<Bounds> parts = shown_parts(*this, frames, true, 1);
        const std::vector<Bounds> solid = shown_parts(*this, frames, false, 4), cells = shown_parts(*this, frames, true, 4);
        const bool handle = handled && authored;
        // Of blocks, only what's made to be carried as a light is held by its stick.
        const Bounds* stem = !handle && (kind != "block" || left_grip) && !(authored && in_fist(parts, fist_at)) ? stem_of(parts, fist_at) : nullptr;
        if (stem) {
            regrip = stem_in_hand(*stem, fist_at);
            rests = false;
        } else if (!parts.empty()) {
            bool found = (!handle && to_touch(solid, fist_at, false, regrip)) || to_touch(cells, fist_at, handle, regrip);
            const Bounds big = biggest(*this, frames);
            // Brought to the hand by a leaf or a corner, it's still beside it.
            const float off = std::max(big.low.x, -big.high.x), most = length(regrip) > 0.01f ? 0 : 0.9f * fist_at.high.x;
            if (!handle && kind != "block" && off > most) found = false;
            if (!found) regrip = on_hand(big, solid.empty() ? cells : solid, fist_at);
            if (!handle && length(regrip) > 0.01f) rests = true;
        }
        shift(hold, regrip);
        // Hytale holds long handles near their end, in one hand.
        if (handle && !rests && long_handled(info)) {
            raised = Vec3{} - up_the_handle(shown_parts(*this, frames, false, 6), fist_at);
            shift(hold, raised);
        }
    }

    bounds = measure();
    reach = std::max(aimed ? bounds.high.z : bounds.high.y, 0.0f);
    tail = std::max(aimed ? -bounds.low.z : -bounds.low.y, 0.0f);
    // How far the handle sticks out of the closed fingers.
    fist = 1;
    if (!rests && !aimed && kind != "glider") {
        const float half_height = kFistHalf.y * fist_unit * 0.5f;
        each_part(*this, frames, [&](const Bounds& b) {
            const Vec3 e = b.extent();
            const bool handle = b.low.x < 0.5f && b.high.x > -0.5f && b.low.z < 0.5f && b.high.z > -0.5f &&
                                b.low.y < half_height && b.high.y > -half_height && e.x < 24 && e.z < 24 &&
                                e.y > std::max(e.x, e.z) * 0.9f;
            if (!handle) return;
            const float side = std::max(-b.low.x, b.high.x) + 0.6f, front = std::max(-b.low.z, b.high.z) + 0.6f;
            fist = std::max({fist, side / (kFistHalf.x * fist_unit), front / (kFistHalf.z * fist_unit)});
        });
        fist = std::min(fist, 1.6f);
    }
    Vec3 l, r;
    glider = glider_bars(*this, l, r);
    find_places(*this, fist_unit, size);
}

bool underside(const std::vector<blocky::Vertex>& mesh, float ahead, float around, float& low) {
    low = 1e30f;
    for (size_t i = 0; i + 2 < mesh.size(); i += 3) {
        const blocky::Vertex *a = &mesh[i], *b = a + 1, *c = a + 2;
        if (std::max({a->z, b->z, c->z}) < ahead - around || std::min({a->z, b->z, c->z}) > ahead + around ||
            std::max({a->x, b->x, c->x}) < -around || std::min({a->x, b->x, c->x}) > around)
            continue;
        low = std::min({low, a->y, b->y, c->y});
    }
    return low < 1e29f;
}

void pose_item(const HeldItem& item, const ItemState& state, std::vector<blocky::Vertex>& out) {
    out.clear();
    if (item.model.parts.empty()) {
        std::vector<blocky::Vertex> cube;
        blocky::build_cube(32, cube);
        for (blocky::Vertex& v : cube) {
            const Vec3 p = transform_point(item.hold, {v.x, v.y, v.z});
            v.x = p.x, v.y = p.y, v.z = p.z;
        }
        out = std::move(cube);
        return;
    }
    Pose pose(item.model.parts.size());
    play(item, item.always, state.time, pose);
    play(item, item.idle, state.time, pose);
    if (item.cocked && state.cocked > 0) {
        Pose back(item.model.parts.size());
        item.cocked.animation.apply(item.model, 0, false, back);
        blend(pose, back, std::min(state.cocked, 1.0f));
        if (const int arrow = item.model.find(kArrow); arrow >= 0 && !state.arrow) {
            // Its tip and feathers are parts of their own.
            for (size_t i = 0; i < pose.size(); ++i)
                for (int up = static_cast<int>(i); up >= 0; up = item.model.parts[static_cast<size_t>(up)].parent)
                    if (up == arrow) pose[i].visible = 0;
        }
    }
    if (state.eating >= 0) play(item, item.eat, state.eating, pose);
    if (item.bow) {
        // Ten frames in, the arrow is on the string; from there to the end the limbs bend.
        if ((state.nocked || state.fetched) && item.charging) {
            constexpr float on_string = 10;
            const float end = std::max(item.charging.animation.duration, on_string);
            item.charging.animation.apply(item.model, 
                                          on_string + (end - on_string) *
                                                          (state.nocked ? std::clamp(state.draw, 0.0f, 1.0f) : 0.0f),
                                          false, pose);
        }
    } else if (state.charging >= 0 && item.charging) {
        play(item, item.charging, state.charging, pose);
    } else if (state.released >= 0 && item.shoot && state.released < item.shoot.seconds()) {
        play(item, item.shoot, state.released, pose);
    }
    // The hand's item point is your hand, wherever an animation moves Hytale's.
    for (size_t i = 0; i < pose.size(); ++i)
        if (is_attachment(item.model.parts[i])) pose[i] = blocky::PartPose{};
    if (state.glow > 0) {
        for (const char* name : item.bow ? kRopes : kStrings) {
            const int string = item.model.find(name);
            if (string >= 0) pose[static_cast<size_t>(string)].glow = state.glow;
        }
    }
    std::vector<Mat4> frames = blocky::part_frames(item.model, pose);
    if (item.bow && state.nocked) {
        // The string itself goes to your fingers.
        for (const char* name : kRopes) {
            const int rope = item.model.find(name);
            if (rope >= 0) pose[static_cast<size_t>(rope)].stretch = {1, 1, 1};
        }
        draw_arrow(item, state.nock, nullptr, frames);
        draw_string(item, state.nock, frames);
    } else if (item.bow && state.fetched) {
        draw_arrow(item, state.nock, &state.arrow_way, frames);
    }
    blocky::build(item.model, pose, frames, item.hold, item.width, item.height, out);
}

bool glider_bars(const HeldItem& item, Vec3& left, Vec3& right, Vec3* ahead) {
    const int l = item.model.find("L-Glider-Handle"), r = item.model.find("R-Glider-Handle");
    if (l < 0 || r < 0) return false;
    const std::vector<Mat4> frames = blocky::part_frames(item.model, {});
    const auto middle = [&](int i) {
        const size_t at = static_cast<size_t>(i);
        return transform_point(item.hold * frames[at], item.model.parts[at].offset);
    };
    left = middle(l), right = middle(r);
    if (ahead) {
        // The bars run fore and aft; ahead is where the glider flies.
        *ahead = normalize(transform_direction(item.hold * frames[static_cast<size_t>(l)], {0, 0, 1}));
        if (ahead->z < 0) *ahead = Vec3{} - *ahead;
    }
    return length(right - left) > 1;
}

Mat4 glider_pose(Vec3 left_hand, Vec3 right_hand, Vec3 up, Vec3 left_bar, Vec3 right_bar, float unit) {
    // Axes from the pair of hands, and the same axes from the pair of bars.
    const auto axes = [](Vec3 left, Vec3 right, Vec3 up_hint) {
        const Vec3 x = normalize(right - left);
        Vec3 y = up_hint - x * dot(up_hint, x);
        y = length(y) > 1e-3f ? normalize(y) : normalize(cross(x, {0, 0, 1}));
        const Vec3 z = cross(x, y), p = (left + right) * 0.5f;
        Mat4 m;
        const Vec3 columns[4] = {x, y, z, p};
        for (int c = 0; c < 4; ++c) m.at(0, c) = columns[c].x, m.at(1, c) = columns[c].y, m.at(2, c) = columns[c].z;
        return m;
    };
    const Mat4 hands = axes(left_hand, right_hand, up);
    const Mat4 bars = axes(left_bar, right_bar, {0, 1, 0});
    return hands * scale({unit, unit, unit}) * inverse_rigid(bars);
}

Mat4 fist_on_bar(Vec3 bar, Vec3 along, Vec3 ahead) {
    along = normalize(along);
    Vec3 z = ahead - along * dot(ahead, along);
    // An arm in line with the bar can't hold it: then it hangs from above.
    if (length(z) < 0.35f * std::max(length(ahead), 1e-4f)) z = Vec3{0, 1, 0} - along * along.y;
    z = normalize(z);
    const Vec3 x = cross(along, z);
    Mat4 m;
    const Vec3 columns[4] = {x, along, z, bar};
    for (int c = 0; c < 4; ++c) m.at(0, c) = columns[c].x, m.at(1, c) = columns[c].y, m.at(2, c) = columns[c].z;
    return m;
}

int parts_through_hand(const HeldItem& item, float fist_unit) {
    const Fist f = fist_box(fist_unit * std::max(item.fist, 1.0f));
    int count = 0;
    each_part(item, blocky::part_frames(item.model, {}), [&](const Bounds& b) { count += through_side(b, f); });
    return count;
}

}  // namespace hvr::held
