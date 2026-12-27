// Hytale's .blockymodel and .blockyanim files: reads them, poses a model's
// parts and builds the triangles to draw. Platform-free, so it can be tested
// against real files on any OS.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "vrmath.h"

namespace hvr::blocky {

struct Quat {
    float x = 0, y = 0, z = 0, w = 1;
};
Quat operator*(Quat a, Quat b);
Quat unit(Quat q);
Quat slerp(Quat a, Quat b, float t);
Mat4 to_matrix(Quat q);

struct Vertex {
    float x, y, z, u, v;
};

// One face's corners on the texture in pixels: bottom left, bottom right, top
// right, top left.
struct Face {
    bool present = false;
    float u[4] = {}, v[4] = {};
};

struct Part {
    enum class Shape { None, Box, Quad };
    enum Side { Front, Back, Left, Right, Top, Bottom };
    std::string name;
    int parent = -1;
    Vec3 position;
    Quat turn;
    Shape shape = Shape::None;
    Vec3 offset, size, stretch{1, 1, 1};
    bool visible = true;
    char normal_axis = 'Z';  // a quad's
    bool normal_negative = false;
    Face faces[6];
};

struct Model {
    std::vector<Part> parts;  // parents before their children
    bool parse(const char* text, size_t size);
    int find(const char* name) const;  // the first part called that, or -1
    bool under(int part, int ancestor) const;  // is it that part, or below it
};

// How far a part is from where its model puts it.
struct PartPose {
    Vec3 move;
    Quat turn;
    Vec3 stretch{1, 1, 1};
    int visible = -1;  // 0 hidden, 1 shown, -1 as the model says
    float glow = 0;    // 0..1: lit up, see glowing()
};

// A vertex carries its part's glow in steps of 2 on its u, which is 0..1 on
// the texture otherwise. The item shader in vr_scene.cpp takes it apart again.
constexpr float kGlowSteps = 16;
float glowing(float u, float glow);
using Pose = std::vector<PartPose>;

struct Animation {
    template <class T>
    struct Key {
        float time;
        T value;
        bool smooth;
    };
    struct Track {
        std::string part;
        std::vector<Key<Vec3>> move, stretch;
        std::vector<Key<Quat>> turn;
        std::vector<Key<bool>> visible;
    };
    float duration = 0;  // frames, at 60 a second
    bool hold = false;   // keeps its last frame instead of starting over
    std::vector<Track> tracks;

    bool parse(const char* text, size_t size);
    const Track* track(const char* part) const;
    // Whether it moves any of the model's parts.
    bool moves(const Model& model) const;
    // Sets the pose of every part the animation has a track for. time is in
    // frames; it wraps around when loop is set, else stops at the end.
    void apply(const Model& model, float time, bool loop, Pose& pose) const;
};
constexpr float kFramesPerSecond = 60.0f;

// Each part's own axes in the model's (units, no stretch): column-major. A
// child sits relative to the middle of its parent's shape, not to its pivot.
std::vector<Mat4> part_frames(const Model& model, const Pose& pose);

// The model's triangles, each vertex moved by frames[part] after base. UVs
// are fractions of a texture width x height pixels, top row first.
void build(const Model& model, const Pose& pose, const std::vector<Mat4>& frames, const Mat4& base, int width,
           int height, std::vector<Vertex>& out);

// A plain block: a cube `size` across standing on the origin, its six faces
// side by side in one texture (in Part::Side order).
void build_cube(float size, std::vector<Vertex>& out);

struct Bounds {
    Vec3 low{1e9f, 1e9f, 1e9f}, high{-1e9f, -1e9f, -1e9f};
    bool empty() const { return low.x > high.x; }
    void add(Vec3 p);
    Vec3 center() const { return (low + high) * 0.5f; }
    Vec3 extent() const { return high - low; }
};
Bounds bounds_of(const std::vector<Vertex>& vertices);

}  // namespace hvr::blocky
