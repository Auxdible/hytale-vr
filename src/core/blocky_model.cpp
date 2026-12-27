#include "blocky_model.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "../../third_party/nlohmann/json.hpp"

namespace hvr::blocky {
namespace {

using json = nlohmann::json;

// Lenient reads: a missing or null field (models have both) gives the fallback.
const json& member(const json& object, const char* key) {
    static const json none;
    if (!object.is_object()) return none;
    const auto it = object.find(key);
    return it == object.end() ? none : *it;
}
float number(const json& object, const char* key, float fallback) {
    const json& value = member(object, key);
    return value.is_number() ? value.get<float>() : fallback;
}
bool flag(const json& object, const char* key, bool fallback) {
    const json& value = member(object, key);
    return value.is_boolean() ? value.get<bool>() : fallback;
}
std::string text(const json& object, const char* key) {
    const json& value = member(object, key);
    return value.is_string() ? value.get<std::string>() : std::string();
}
Vec3 vec(const json& v, Vec3 fallback = {}) {
    return {number(v, "x", fallback.x), number(v, "y", fallback.y), number(v, "z", fallback.z)};
}
Quat quat(const json& q) { return unit({number(q, "x", 0), number(q, "y", 0), number(q, "z", 0), number(q, "w", 1)}); }

// The UV rules (offset, mirror, angle) are the ones the character's arms use.
Face face_uv(const json& layout, const char* side, float w, float h) {
    Face face;
    const json& f = member(layout, side);
    if (!f.is_object()) return face;
    const Vec3 offset = vec(member(f, "offset"));
    const json& mirror = member(f, "mirror");
    const int angle = ((static_cast<int>(number(f, "angle", 0)) % 360) + 360) % 360;
    float sx = flag(mirror, "x", false) ? -1.0f : 1.0f, sy = flag(mirror, "y", false) ? -1.0f : 1.0f;
    float x0 = offset.x, y0 = offset.y, x1, y1;
    if (angle == 90) {
        std::swap(w, h), std::swap(sx, sy), sx = -sx;
        x1 = x0 + w * sx, y1 = y0, y0 += h * sy;
    } else if (angle == 180) {
        x1 = x0, x0 -= w * sx, y1 = y0, y0 -= h * sy;
    } else if (angle == 270) {
        std::swap(w, h), std::swap(sx, sy), sy = -sy;
        x1 = x0, x0 += w * sx, y1 = y0 + h * sy;
    } else {
        x1 = x0 + w * sx, y1 = y0 + h * sy;
    }
    // Top left, top right, bottom left, bottom right; turned with the angle.
    std::pair<float, float> c[4] = {{x0, y0}, {x1, y0}, {x0, y1}, {x1, y1}};
    for (int left = angle; left > 0; left -= 90) {
        const auto first = c[0];
        c[0] = c[2], c[2] = c[3], c[3] = c[1], c[1] = first;
    }
    const int order[4] = {2, 3, 1, 0};
    for (int i = 0; i < 4; ++i) face.u[i] = c[order[i]].first, face.v[i] = c[order[i]].second;
    face.present = true;
    return face;
}

constexpr size_t kMaxParts = 4096;

void read_parts(const json& nodes, int parent, int depth, std::vector<Part>& out) {
    if (!nodes.is_array() || depth > 64) return;
    for (const json& node : nodes) {
        if (!node.is_object() || out.size() >= kMaxParts) continue;
        Part part;
        part.name = text(node, "name");
        part.parent = parent;
        part.position = vec(member(node, "position"));
        part.turn = quat(member(node, "orientation"));
        const json& shape = member(node, "shape");
        const json& settings = member(shape, "settings");
        const json& layout = member(shape, "textureLayout");
        part.offset = vec(member(shape, "offset"));
        part.stretch = vec(member(shape, "stretch"), {1, 1, 1});
        part.size = vec(member(settings, "size"));
        part.visible = flag(shape, "visible", true);
        const Vec3 s = part.size;
        const std::string type = text(shape, "type");
        if (type == "box") {
            part.shape = Part::Shape::Box;
            part.faces[Part::Front] = face_uv(layout, "front", s.x, s.y);
            part.faces[Part::Back] = face_uv(layout, "back", s.x, s.y);
            part.faces[Part::Left] = face_uv(layout, "left", s.z, s.y);
            part.faces[Part::Right] = face_uv(layout, "right", s.z, s.y);
            part.faces[Part::Top] = face_uv(layout, "top", s.x, s.z);
            part.faces[Part::Bottom] = face_uv(layout, "bottom", s.x, s.z);
        } else if (type == "quad") {
            part.shape = Part::Shape::Quad;
            part.faces[Part::Front] = face_uv(layout, "front", s.x, s.y);
            const std::string normal = text(settings, "normal");
            if (normal.size() == 2) part.normal_axis = normal[1], part.normal_negative = normal[0] == '-';
        }
        out.push_back(std::move(part));
        read_parts(member(node, "children"), static_cast<int>(out.size()) - 1, depth + 1, out);
    }
}

Vec3 mix(Vec3 a, Vec3 b, float t) { return a + (b - a) * t; }
Quat mix(Quat a, Quat b, float t) { return slerp(a, b, t); }

template <class T>
T sample(const std::vector<Animation::Key<T>>& keys, float time) {
    if (time <= keys.front().time) return keys.front().value;
    for (size_t i = 1; i < keys.size(); ++i) {
        const auto &a = keys[i - 1], &b = keys[i];
        if (time > b.time) continue;
        const float span = b.time - a.time;
        float t = span > 1e-4f ? (time - a.time) / span : 1.0f;
        if (a.smooth) t = t * t * (3 - 2 * t);
        return mix(a.value, b.value, t);
    }
    return keys.back().value;
}

template <class T, class Read>
void read_keys(const json& list, std::vector<Animation::Key<T>>& out, Read read) {
    if (!list.is_array()) return;
    for (const json& key : list) {
        const json& delta = member(key, "delta");
        if (delta.is_null()) continue;
        out.push_back({number(key, "time", 0), read(delta), text(key, "interpolationType") != "linear"});
    }
    std::stable_sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.time < b.time; });
}

void emit(std::vector<Vertex>& out, const Mat4& m, const Vec3 (&corner)[4], const Face& face, float w, float h) {
    for (int i : {0, 1, 2, 0, 2, 3}) {
        const Vec3 p = transform_point(m, corner[i]);
        out.push_back({p.x, p.y, p.z, face.u[i] / w, face.v[i] / h});
    }
}

void emit_box(std::vector<Vertex>& out, const Mat4& m, Vec3 a, Vec3 b, const Face (&faces)[6], float w, float h) {
    const Vec3 corners[6][4] = {
        {{a.x, a.y, b.z}, {b.x, a.y, b.z}, {b.x, b.y, b.z}, {a.x, b.y, b.z}},  // front
        {{b.x, a.y, a.z}, {a.x, a.y, a.z}, {a.x, b.y, a.z}, {b.x, b.y, a.z}},  // back
        {{a.x, a.y, a.z}, {a.x, a.y, b.z}, {a.x, b.y, b.z}, {a.x, b.y, a.z}},  // left
        {{b.x, a.y, b.z}, {b.x, a.y, a.z}, {b.x, b.y, a.z}, {b.x, b.y, b.z}},  // right
        {{a.x, b.y, b.z}, {b.x, b.y, b.z}, {b.x, b.y, a.z}, {a.x, b.y, a.z}},  // top
        {{a.x, a.y, a.z}, {b.x, a.y, a.z}, {b.x, a.y, b.z}, {a.x, a.y, b.z}},  // bottom
    };
    for (int f = 0; f < 6; ++f)
        if (faces[f].present) emit(out, m, corners[f], faces[f], w, h);
}

}  // namespace

Quat operator*(Quat a, Quat b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}

Quat unit(Quat q) {
    const float l = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (!(l > 1e-6f)) return {};
    return {q.x / l, q.y / l, q.z / l, q.w / l};
}

Quat slerp(Quat a, Quat b, float t) {
    float d = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    if (d < 0) b = {-b.x, -b.y, -b.z, -b.w}, d = -d;
    float ka = 1 - t, kb = t;
    if (d < 0.9995f) {
        const float angle = std::acos(d), s = std::sin(angle);
        ka = std::sin(ka * angle) / s, kb = std::sin(kb * angle) / s;
    }
    return unit({a.x * ka + b.x * kb, a.y * ka + b.y * kb, a.z * ka + b.z * kb, a.w * ka + b.w * kb});
}

Mat4 to_matrix(Quat q) {
    Mat4 m;
    m.at(0, 0) = 1 - 2 * (q.y * q.y + q.z * q.z), m.at(0, 1) = 2 * (q.x * q.y - q.z * q.w), m.at(0, 2) = 2 * (q.x * q.z + q.y * q.w);
    m.at(1, 0) = 2 * (q.x * q.y + q.z * q.w), m.at(1, 1) = 1 - 2 * (q.x * q.x + q.z * q.z), m.at(1, 2) = 2 * (q.y * q.z - q.x * q.w);
    m.at(2, 0) = 2 * (q.x * q.z - q.y * q.w), m.at(2, 1) = 2 * (q.y * q.z + q.x * q.w), m.at(2, 2) = 1 - 2 * (q.x * q.x + q.y * q.y);
    return m;
}

bool Model::parse(const char* data, size_t size) {
    parts.clear();
    const json file = json::parse(data, data + size, nullptr, false);
    if (file.is_discarded()) return false;
    read_parts(member(file, "nodes"), -1, 0, parts);
    return !parts.empty();
}

int Model::find(const char* name) const {
    for (size_t i = 0; i < parts.size(); ++i)
        if (parts[i].name == name) return static_cast<int>(i);
    return -1;
}

bool Model::under(int part, int ancestor) const {
    for (; part >= 0; part = parts[static_cast<size_t>(part)].parent)
        if (part == ancestor) return true;
    return false;
}

bool Animation::parse(const char* data, size_t size) {
    *this = Animation{};
    const json file = json::parse(data, data + size, nullptr, false);
    if (file.is_discarded()) return false;
    duration = number(file, "duration", 0);
    hold = flag(file, "holdLastKeyframe", false);
    const json& nodes = member(file, "nodeAnimations");
    if (!nodes.is_object()) return false;
    for (const auto& [name, channels] : nodes.items()) {
        Track track;
        track.part = name;
        const auto read_vec = [](const json& v) { return vec(v); };
        read_keys<Vec3>(member(channels, "position"), track.move, read_vec);
        read_keys<Vec3>(member(channels, "shapeStretch"), track.stretch, [](const json& v) { return vec(v, {1, 1, 1}); });
        read_keys<Quat>(member(channels, "orientation"), track.turn, [](const json& q) { return quat(q); });
        read_keys<bool>(member(channels, "shapeVisible"), track.visible,
                        [](const json& v) { return !v.is_boolean() || v.get<bool>(); });
        if (!track.move.empty() || !track.stretch.empty() || !track.turn.empty() || !track.visible.empty())
            tracks.push_back(std::move(track));
    }
    return true;
}

const Animation::Track* Animation::track(const char* part) const {
    for (const Track& t : tracks)
        if (t.part == part) return &t;
    return nullptr;
}

bool Animation::moves(const Model& model) const {
    for (const Track& t : tracks)
        if (model.find(t.part.c_str()) >= 0) return true;
    return false;
}

void Animation::apply(const Model& model, float time, bool loop, Pose& pose) const {
    pose.resize(model.parts.size());
    if (loop && duration > 0) time = std::fmod(std::max(time, 0.0f), duration);
    for (const Track& t : tracks) {
        for (size_t i = 0; i < model.parts.size(); ++i) {
            if (model.parts[i].name != t.part) continue;  // several parts can share a name
            PartPose& p = pose[i];
            if (!t.move.empty()) p.move = sample(t.move, time);
            if (!t.turn.empty()) p.turn = sample(t.turn, time);
            if (!t.stretch.empty()) p.stretch = sample(t.stretch, time);
            if (!t.visible.empty()) {
                bool shown = t.visible.front().value;
                for (const auto& key : t.visible)
                    if (key.time <= time) shown = key.value;
                p.visible = shown ? 1 : 0;
            }
        }
    }
}

std::vector<Mat4> part_frames(const Model& model, const Pose& pose) {
    std::vector<Mat4> frames(model.parts.size());
    for (size_t i = 0; i < model.parts.size(); ++i) {
        const Part& part = model.parts[i];
        const PartPose p = i < pose.size() ? pose[i] : PartPose{};
        Mat4 own = to_matrix(part.turn * p.turn);
        Vec3 at = part.position + p.move;
        if (part.parent >= 0) at = at + model.parts[static_cast<size_t>(part.parent)].offset;
        own.at(0, 3) = at.x, own.at(1, 3) = at.y, own.at(2, 3) = at.z;
        frames[i] = part.parent >= 0 ? frames[static_cast<size_t>(part.parent)] * own : own;
    }
    return frames;
}

float glowing(float u, float glow) { return u + 2 * std::round(std::clamp(glow, 0.0f, 1.0f) * kGlowSteps); }

void build(const Model& model, const Pose& pose, const std::vector<Mat4>& frames, const Mat4& base, int width,
           int height, std::vector<Vertex>& out) {
    const float w = static_cast<float>(std::max(width, 1)), h = static_cast<float>(std::max(height, 1));
    for (size_t i = 0; i < model.parts.size() && i < frames.size(); ++i) {
        const Part& part = model.parts[i];
        const PartPose p = i < pose.size() ? pose[i] : PartPose{};
        if (part.shape == Part::Shape::None || !(p.visible < 0 ? part.visible : p.visible != 0)) continue;
        const Vec3 s{part.size.x * part.stretch.x * p.stretch.x * 0.5f, part.size.y * part.stretch.y * p.stretch.y * 0.5f,
                     part.size.z * part.stretch.z * p.stretch.z * 0.5f};
        const Vec3 o = part.offset;
        const Mat4 m = base * frames[i];
        if (part.shape == Part::Shape::Box) {
            if (s.x == 0 && s.y == 0 && s.z == 0) continue;
            const size_t first = out.size();
            emit_box(out, m, o - s, o + s, part.faces, w, h);
            if (p.glow > 0)
                for (size_t v = first; v < out.size(); ++v) out[v].u = glowing(out[v].u, p.glow);
            continue;
        }
        if (!part.faces[Part::Front].present || (s.x == 0 && s.y == 0)) continue;
        Vec3 q[4];
        for (int c = 0; c < 4; ++c) {
            // Facing its normal: right and up on the texture, in the part's axes.
            const float x = (c == 1 || c == 2 ? s.x : -s.x), y = c >= 2 ? s.y : -s.y;
            const float side = part.normal_negative ? -1.0f : 1.0f;
            if (part.normal_axis == 'X') q[c] = o + Vec3{0, y, -x * side};
            else if (part.normal_axis == 'Y') q[c] = o + Vec3{x, 0, -y * side};
            else q[c] = o + Vec3{x * side, y, 0};
        }
        emit(out, m, q, part.faces[Part::Front], w, h);
    }
}

void build_cube(float size, std::vector<Vertex>& out) {
    Face faces[6];
    for (int f = 0; f < 6; ++f) {
        const float l = static_cast<float>(f), r = l + 1;
        faces[f].present = true;
        const float u[4] = {l, r, r, l}, v[4] = {1, 1, 0, 0};
        for (int c = 0; c < 4; ++c) faces[f].u[c] = u[c], faces[f].v[c] = v[c];
    }
    const float s = size * 0.5f;
    emit_box(out, Mat4{}, {-s, 0, -s}, {s, size, s}, faces, 6, 1);
}

void Bounds::add(Vec3 p) {
    low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
    high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
}

Bounds bounds_of(const std::vector<Vertex>& vertices) {
    Bounds b;
    for (const Vertex& v : vertices) b.add({v.x, v.y, v.z});
    return b;
}

}  // namespace hvr::blocky
