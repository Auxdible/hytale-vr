#include "world_ui.h"

#include <windows.h>
#include <smmintrin.h>

#include <atomic>
#include <cstring>
#include <map>
#include <mutex>
#include <unordered_map>

#include "../core/rowing.h"
#include "log.h"

namespace hvr::world_ui {
namespace {

// --- Copies of Hytale's buffers ---

struct Copy {
    std::vector<uint8_t> data;
    size_t want = 256 * 1024;  // how much of the buffer has been of use
    uint8_t* map = nullptr;
    size_t map_offset = 0, map_length = 0;
};
constexpr size_t kMostCopied = 16u << 20;
std::mutex g_mutex;
std::unordered_map<GLuint, Copy> g_copies;
std::atomic<bool> g_any_copies{false};
std::unordered_map<GLuint, GLuint> g_tex_buffers;  // buffer textures and their buffers

// Mapped memory may be write-combined, where ordinary reads crawl.
void read_mapped(uint8_t* to, const uint8_t* from, size_t size) {
    while (size && (reinterpret_cast<uintptr_t>(from) & 15)) *to++ = *from++, --size;
    for (; size >= 16; size -= 16, from += 16, to += 16)
        _mm_storeu_si128(reinterpret_cast<__m128i*>(to),
                         _mm_stream_load_si128(reinterpret_cast<__m128i*>(const_cast<uint8_t*>(from))));
    while (size--) *to++ = *from++;
}

void store(Copy& copy, size_t offset, size_t size, const void* data, bool mapped) {
    if (offset >= copy.want) return;
    size = std::min(size, copy.want - offset);
    if (copy.data.size() < offset + size) copy.data.resize(offset + size);
    if (mapped) read_mapped(copy.data.data() + offset, static_cast<const uint8_t*>(data), size);
    else std::memcpy(copy.data.data() + offset, data, size);
}

// The first `size` bytes of a buffer into out. Starts copying the buffer when it
// wasn't yet, so what's put in it from then on can be read.
bool read_copy(GLuint buffer, size_t offset, size_t size, std::vector<uint8_t>& out) {
    if (!buffer || offset + size > kMostCopied) return false;
    std::lock_guard lock(g_mutex);
    Copy& copy = g_copies[buffer];
    g_any_copies = true;
    copy.want = std::max(copy.want, std::min(kMostCopied, (offset + size) * 5 / 4));
    if (copy.data.size() < offset + size) return false;
    out.assign(copy.data.begin() + static_cast<ptrdiff_t>(offset),
               copy.data.begin() + static_cast<ptrdiff_t>(offset + size));
    return true;
}

// --- Bodies ---

constexpr int kMostBodies = 1 << 14;
constexpr size_t kBodyFloats = 32;  // ENTITY_DATA_SIZE, 8 texels of 4
std::vector<int> g_body_ids;
std::vector<int> g_body_seen;  // the frame each was last noted
int g_ids_frame = -1;
int g_bodies_frame = -1;
GLuint g_bodies_buffer = 0;

// What Hytale put in the buffer for the bodies it drew this frame.
bool read_drawn(int frame, std::vector<uint8_t>& raw) {
    if (g_ids_frame != frame || g_bodies_frame != frame || g_body_ids.empty()) return false;
    const int last = *std::max_element(g_body_ids.begin(), g_body_ids.end());
    return read_copy(g_bodies_buffer, 0, static_cast<size_t>(last + 1) * kBodyFloats * 4, raw);
}

std::vector<Body> read_bodies(int frame) {
    std::vector<Body> bodies;
    std::vector<uint8_t> raw;
    if (!read_drawn(frame, raw)) return bodies;
    for (int id : g_body_ids) {
        float f[kBodyFloats];
        std::memcpy(f, raw.data() + static_cast<size_t>(id) * sizeof(f), sizeof(f));
        // The model matrix, then (last texel) one over its height in model units.
        const float size = length({f[4], f[5], f[6]});
        Body body;
        body.feet = {f[12], f[13], f[14]};
        if (!(size > 1e-5f) || std::fabs(f[15] - 1.0f) > 1e-3f || !(length(body.feet) < 1000)) continue;
        if (f[28] > 1e-5f) body.height = std::fmax(0.3f, std::fmin(12.0f, size / f[28]));
        bodies.push_back(body);
    }
    return bodies;
}

// --- The HUD's vertices ---

struct Attribute {
    GLuint index = 0;
    bool present = false, normalized = false, integer = false;
    GLint size = 0;
    GLenum type = 0;
    size_t offset = 0;
};
enum { kPosition, kTexCoords, kScissor, kMaskBounds, kFill, kFont, kOutline, kPages, kMaskArea, kAttributes };
const char* const kNames[kAttributes] = {"vertPosition",  "vertTexCoords", "vertScissor",
                                         "vertMaskBounds", "vertFillColor", "vertFontId",
                                         "vertOutlineColor", "vertTexturePages", "vertMaskTextureArea"};

struct Layout {
    bool ok = false;
    int frame = -100000;
    GLuint buffer = 0;
    GLint stride = 0;
    Attribute attributes[kAttributes];
    uint8_t corners[6] = {};  // the order a quad's two triangles take its corners in
    GLint atlas_unit = -1, texture_unit = -1;
};
// By program and vertex array. Asked of the driver, so only once in a while.
std::map<std::pair<GLuint, GLint>, Layout> g_layouts;
constexpr int kLookAgain = 600;

int component_size(GLenum type) {
    switch (type) {
        case gl::FLOAT: case gl::INT_: case gl::UNSIGNED_INT: return 4;
        case gl::SHORT_: case gl::UNSIGNED_SHORT: return 2;
        case gl::BYTE_: case gl::UNSIGNED_BYTE: return 1;
        default: return 0;
    }
}

float component(const Attribute& a, const uint8_t* vertex, int i) {
    const uint8_t* p = vertex + a.offset + i * component_size(a.type);
    const auto as = [&]<typename T>(T value, float top) {
        std::memcpy(&value, p, sizeof(value));
        return a.normalized ? static_cast<float>(value) / top : static_cast<float>(value);
    };
    switch (a.type) {
        case gl::FLOAT: { float f; std::memcpy(&f, p, 4); return f; }
        case gl::INT_: return as(int32_t{}, 2147483647.0f);
        case gl::UNSIGNED_INT: return as(uint32_t{}, 4294967295.0f);
        case gl::SHORT_: return as(int16_t{}, 32767.0f);
        case gl::UNSIGNED_SHORT: return as(uint16_t{}, 65535.0f);
        case gl::BYTE_: return as(int8_t{}, 127.0f);
        default: return as(uint8_t{}, 255.0f);
    }
}

GLint sampler_unit(GLuint program, const char* name) {
    const GLint location = glr.glGetUniformLocation(program, name);
    if (location < 0) return -1;
    GLfloat unit = -1;
    glr.glGetUniformfv(program, location, &unit);
    return static_cast<GLint>(unit);
}

size_t index_size(GLenum type) { return type == gl::UNSIGNED_INT ? 4 : type == gl::UNSIGNED_SHORT ? 2 : 0; }

uint32_t index_at(const uint8_t* raw, size_t size, int i) {
    if (size == 4) { uint32_t v; std::memcpy(&v, raw + 4 * i, 4); return v; }
    uint16_t v;
    std::memcpy(&v, raw + 2 * i, 2);
    return v;
}

void learn_layout(const HudDraw& draw, Layout& layout) {
    const auto fail = [&](const char* why) {
        static bool logged = false;
        if (!logged) logf("Health bars: can't pick them out of Hytale's HUD (%s); they stay on it", why);
        logged = true;
    };
    layout = Layout{};
    layout.frame = draw.frame;
    if (!glr.glGetAttribLocation || !glr.glGetVertexAttribiv || !glr.glGetVertexAttribPointerv)
        return fail("no way to ask about its vertices");
    for (int i = 0; i < kAttributes; ++i) {
        const GLint location = glr.glGetAttribLocation(draw.program, kNames[i]);
        if (location < 0) {
            if (i == kOutline || i == kPages || i == kMaskArea || i == kMaskBounds) continue;
            return fail(kNames[i]);
        }
        Attribute& a = layout.attributes[i];
        a.index = static_cast<GLuint>(location);
        GLint enabled = 0, buffer = 0, stride = 0, type = 0, normalized = 0, integer = 0;
        glr.glGetVertexAttribiv(a.index, gl::VERTEX_ATTRIB_ARRAY_ENABLED, &enabled);
        glr.glGetVertexAttribiv(a.index, gl::VERTEX_ATTRIB_ARRAY_BUFFER_BINDING, &buffer);
        glr.glGetVertexAttribiv(a.index, gl::VERTEX_ATTRIB_ARRAY_SIZE, &a.size);
        glr.glGetVertexAttribiv(a.index, gl::VERTEX_ATTRIB_ARRAY_STRIDE, &stride);
        glr.glGetVertexAttribiv(a.index, gl::VERTEX_ATTRIB_ARRAY_TYPE, &type);
        glr.glGetVertexAttribiv(a.index, gl::VERTEX_ATTRIB_ARRAY_NORMALIZED, &normalized);
        glr.glGetVertexAttribiv(a.index, 0x88FD /* VERTEX_ATTRIB_ARRAY_INTEGER */, &integer);
        void* pointer = nullptr;
        glr.glGetVertexAttribPointerv(a.index, gl::VERTEX_ATTRIB_ARRAY_POINTER, &pointer);
        a.type = static_cast<GLenum>(type), a.normalized = normalized != 0, a.integer = integer != 0;
        a.offset = reinterpret_cast<uintptr_t>(pointer);
        a.present = true;
        if (layout.buffer == 0) layout.buffer = static_cast<GLuint>(buffer), layout.stride = stride;
        if (!enabled || !buffer || static_cast<GLuint>(buffer) != layout.buffer || stride != layout.stride || stride <= 0 ||
            !component_size(a.type) || a.size < 1 || a.size > 4 ||
            a.offset + static_cast<size_t>(a.size * component_size(a.type)) > static_cast<size_t>(stride))
            return fail(kNames[i]);
    }
    const auto floats = [&](int i, int n) { return layout.attributes[i].type == gl::FLOAT && layout.attributes[i].size >= n; };
    if (!floats(kPosition, 2) || !floats(kScissor, 4) || layout.attributes[kTexCoords].size < 2 ||
        layout.attributes[kFill].size < 4 || (layout.attributes[kMaskBounds].present && !floats(kMaskBounds, 4)) ||
        (layout.attributes[kPages].present && layout.attributes[kPages].size < 2) ||
        (layout.attributes[kOutline].present && layout.attributes[kOutline].size < 4))
        return fail("its vertices aren't laid out as expected");
    // Quads: every six indices take the corners 4n to 4n + 3.
    const size_t each = index_size(draw.type);
    uint8_t raw[24];
    const GLintptr at = static_cast<GLintptr>(reinterpret_cast<uintptr_t>(draw.indices));
    glr.glGetBufferSubData(0x8893 /* ELEMENT_ARRAY_BUFFER */, at, static_cast<GLsizeiptr>(6 * each), raw);
    const uint32_t first = static_cast<uint32_t>(static_cast<size_t>(at) / each / 6 * 4);
    int seen = 0;
    for (int i = 0; i < 6; ++i) {
        const uint32_t corner = index_at(raw, each, i) - first;
        if (corner > 3) return fail("its triangles aren't plain quads");
        layout.corners[i] = static_cast<uint8_t>(corner);
        seen |= 1 << corner;
    }
    if (seen != 15) return fail("its triangles aren't plain quads");
    layout.atlas_unit = sampler_unit(draw.program, "uTextureAtlas");
    layout.texture_unit = sampler_unit(draw.program, "uTexture");
    layout.ok = glr.glGetError() == 0;
    if (!layout.ok) fail("the driver wouldn't say");
}

struct TextureSize {
    int frame = -100000;
    GLint width = 0, height = 0;
};
std::unordered_map<GLuint, TextureSize> g_texture_sizes;

TextureSize texture_size(const HudDraw& draw, bool atlas, GLint unit) {
    if (unit < 0 || unit >= draw.units) return {};
    const GLuint texture = atlas ? draw.tex2d_array[unit] : draw.tex2d[unit];
    if (!texture) return {};
    std::lock_guard lock(g_mutex);
    TextureSize& size = g_texture_sizes[texture];
    if (draw.frame - size.frame < kLookAgain && size.frame <= draw.frame) return size;
    size.frame = draw.frame;
    const GLenum target = atlas ? gl::TEXTURE_2D_ARRAY : gl::TEXTURE_2D;
    GLint active = 0;
    glr.glGetIntegerv(0x84E0 /* ACTIVE_TEXTURE */, &active);
    glr.glActiveTexture(gl::TEXTURE0 + static_cast<GLenum>(unit));
    glr.glGetTexLevelParameteriv(target, 0, gl::TEXTURE_WIDTH, &size.width);
    glr.glGetTexLevelParameteriv(target, 0, gl::TEXTURE_HEIGHT, &size.height);
    glr.glActiveTexture(static_cast<GLenum>(active));
    return size;
}

// --- What find found, for the draws after it ---

struct Piece {
    Element element;
    float depth = 0;
    size_t first_index = 0, indices = 0;  // in our own buffers
};
std::vector<Piece> g_pieces;
std::vector<uint8_t> g_vertices;
const Layout* g_layout = nullptr;
GLuint g_vao = 0, g_vbo = 0, g_ibo = 0;
size_t g_ibo_quads = 0;
uint8_t g_ibo_corners[6] = {};
// This frame's bars so far.
int g_bars_frame = -1;
std::vector<Rect> g_bars;
std::vector<float> g_bar_depths;
float g_last_depth = 6;  // for a bar whose mob can't be told

// Copies a quad, cut to its scissor rectangle, which is in window pixels and
// would cut it wrongly where it's drawn now. False when nothing is left.
bool copy_quad(const Layout& layout, const uint8_t* quad, const HudDraw& draw) {
    const size_t stride = static_cast<size_t>(layout.stride);
    const Attribute& position = layout.attributes[kPosition];
    const Attribute& coords = layout.attributes[kTexCoords];
    const Attribute& scissor = layout.attributes[kScissor];
    // Window pixels (from the top left) to the UI's units.
    const Mat4& m = draw.matrix;
    const float w = static_cast<float>(draw.width), h = static_cast<float>(draw.height);
    const auto unit_x = [&](float px) { return (px / w * 2 - 1 - m.at(0, 3)) / m.at(0, 0); };
    const auto unit_y = [&](float py) { return (1 - py / h * 2 - m.at(1, 3)) / m.at(1, 1); };
    const float sx = component(scissor, quad, 0), sy = component(scissor, quad, 1);
    const Rect cut{unit_x(sx), unit_y(sy), unit_x(sx + component(scissor, quad, 2)), unit_y(sy + component(scissor, quad, 3))};
    float x[4], y[4], u[4], v[4];
    int lo_x = 0, hi_x = 0, lo_y = 0, hi_y = 0;
    for (int c = 0; c < 4; ++c) {
        const uint8_t* vertex = quad + stride * static_cast<size_t>(c);
        x[c] = component(position, vertex, 0), y[c] = component(position, vertex, 1);
        u[c] = component(coords, vertex, 0), v[c] = component(coords, vertex, 1);
        if (x[c] < x[lo_x]) lo_x = c;
        if (x[c] > x[hi_x]) hi_x = c;
        if (y[c] < y[lo_y]) lo_y = c;
        if (y[c] > y[hi_y]) hi_y = c;
    }
    const float wide = x[hi_x] - x[lo_x], tall = y[hi_y] - y[lo_y];
    if (wide <= 0 || tall <= 0) return false;
    if (x[hi_x] <= cut.x0 || x[lo_x] >= cut.x1 || y[hi_y] <= cut.y0 || y[lo_y] >= cut.y1) return false;
    const float u_slope = (u[hi_x] - u[lo_x]) / wide, v_slope = (v[hi_y] - v[lo_y]) / tall;
    const float everywhere[4] = {-1e6f, -1e6f, 2e6f, 2e6f}, nowhere[4] = {};
    for (int c = 0; c < 4; ++c) {
        const size_t at = g_vertices.size();
        const uint8_t* vertex = quad + stride * static_cast<size_t>(c);
        g_vertices.insert(g_vertices.end(), vertex, vertex + stride);
        uint8_t* out = g_vertices.data() + at;
        if (coords.type == gl::FLOAT) {
            const float p[2] = {std::fmax(cut.x0, std::fmin(cut.x1, x[c])), std::fmax(cut.y0, std::fmin(cut.y1, y[c]))};
            const float t[2] = {u[c] + (p[0] - x[c]) * u_slope, v[c] + (p[1] - y[c]) * v_slope};
            std::memcpy(out + position.offset, p, sizeof(p));
            std::memcpy(out + coords.offset, t, sizeof(t));
        }
        std::memcpy(out + scissor.offset, everywhere, sizeof(everywhere));
        if (layout.attributes[kMaskBounds].present)
            std::memcpy(out + layout.attributes[kMaskBounds].offset, nowhere, sizeof(nowhere));
    }
    return true;
}

}  // namespace

void on_buffer_data(GLuint buffer, GLsizeiptr size, const void* data) {
    if (!g_any_copies || !data || size <= 0) return;
    std::lock_guard lock(g_mutex);
    const auto it = g_copies.find(buffer);
    if (it != g_copies.end()) store(it->second, 0, static_cast<size_t>(size), data, false);
}

void on_buffer_sub_data(GLuint buffer, GLintptr offset, GLsizeiptr size, const void* data) {
    if (!g_any_copies || !data || offset < 0 || size <= 0) return;
    std::lock_guard lock(g_mutex);
    const auto it = g_copies.find(buffer);
    if (it != g_copies.end()) store(it->second, static_cast<size_t>(offset), static_cast<size_t>(size), data, false);
}

void on_map(GLuint buffer, GLintptr offset, GLsizeiptr length, void* pointer) {
    if (!g_any_copies || !pointer || offset < 0 || length <= 0) return;
    std::lock_guard lock(g_mutex);
    const auto it = g_copies.find(buffer);
    if (it == g_copies.end()) return;
    it->second.map = static_cast<uint8_t*>(pointer);
    it->second.map_offset = static_cast<size_t>(offset);
    it->second.map_length = static_cast<size_t>(length);
}

void on_unmap(GLuint buffer) {
    if (!g_any_copies) return;
    std::lock_guard lock(g_mutex);
    const auto it = g_copies.find(buffer);
    if (it == g_copies.end() || !it->second.map) return;
    store(it->second, it->second.map_offset, it->second.map_length, it->second.map, true);
    it->second.map = nullptr;
}

void on_delete_buffers(GLsizei count, const GLuint* buffers) {
    if (!g_any_copies) return;
    std::lock_guard lock(g_mutex);
    for (GLsizei i = 0; i < count; ++i) g_copies.erase(buffers[i]);
}

void on_tex_buffer(GLuint texture, GLuint buffer) {
    std::lock_guard lock(g_mutex);
    g_tex_buffers[texture] = buffer;
}

void on_texture_change(GLuint texture) {
    std::lock_guard lock(g_mutex);
    g_texture_sizes.erase(texture);
}

void on_draw_id(int frame, GLint id) {
    if (id < 0 || id >= kMostBodies) return;
    if (g_ids_frame != frame) g_body_ids.clear(), g_ids_frame = frame;
    if (g_body_seen.empty()) g_body_seen.assign(kMostBodies, -1);
    if (g_body_seen[static_cast<size_t>(id)] == frame) return;
    g_body_seen[static_cast<size_t>(id)] = frame;
    g_body_ids.push_back(id);
}

void on_bodies(int frame, GLuint texture) {
    if (g_bodies_frame == frame || !texture) return;
    {
        std::lock_guard lock(g_mutex);
        const auto it = g_tex_buffers.find(texture);
        if (it == g_tex_buffers.end()) return;
        g_bodies_buffer = it->second;
        g_copies[g_bodies_buffer];  // copied from its next filling on
        g_any_copies = true;
    }
    g_bodies_frame = frame;
}

bool find_boat(int frame, Mat4& body) {
    std::vector<uint8_t> raw;
    if (!read_drawn(frame, raw)) return false;
    float nearest = 1e9f, under = 1e9f, under_size = 0;
    Vec3 under_at;
    for (int id : g_body_ids) {
        Mat4 m;
        std::memcpy(m.m, raw.data() + static_cast<size_t>(id) * kBodyFloats * 4, sizeof(m.m));
        const Vec3 at = position_of(m);
        const float off = at.x * at.x + at.z * at.z;
        if (off < under) under = off, under_at = at, under_size = length({m.at(0, 0), m.at(1, 0), m.at(2, 0)});
        if (!is_own_boat(m)) continue;
        if (off < nearest) nearest = off, body = m;
    }
    static int missed = 0;
    missed = nearest < 1e9f ? 0 : missed + 1;
    if (missed == 200)
        logf("Boat: can't find yours among %zu bodies drawn; the nearest is at %.2f %.2f %.2f, a unit %.4f blocks",
             g_body_ids.size(), under_at.x, under_at.y, under_at.z, under_size);
    return nearest < 1e9f;
}

bool find(const HudDraw& draw) {
    g_pieces.clear();
    const size_t each = index_size(draw.type);
    if (!each || draw.count <= 0 || draw.count % 6 || draw.vao < 0 || draw.matrix_location < 0 || draw.width <= 0) return false;
    const size_t first_index = reinterpret_cast<uintptr_t>(draw.indices) / each;
    if (first_index % 6) return false;
    // Only a plain 2D matrix, which UI pixels go through one for one.
    const Mat4& m = draw.matrix;
    if (is_perspective(m) || m.at(0, 0) == 0 || m.at(1, 1) == 0 || m.at(0, 1) != 0 || m.at(1, 0) != 0) return false;

    Layout& layout = g_layouts[{draw.program, draw.vao}];
    if (draw.frame - layout.frame >= kLookAgain) learn_layout(draw, layout);
    if (!layout.ok) return false;
    const size_t first = first_index / 6, count = static_cast<size_t>(draw.count) / 6;
    const size_t stride = static_cast<size_t>(layout.stride), quad_bytes = stride * 4;
    static std::vector<uint8_t> raw;
    if (!read_copy(layout.buffer, first * quad_bytes, count * quad_bytes, raw)) return false;

    const TextureSize atlas = texture_size(draw, true, layout.atlas_unit);
    const TextureSize loose = texture_size(draw, false, layout.texture_unit);
    static std::vector<Quad> quads;
    quads.assign(count, Quad{});
    for (size_t i = 0; i < count; ++i) {
        const uint8_t* at = raw.data() + i * quad_bytes;
        Quad& q = quads[i];
        float u0 = 0, u1 = 0, v0 = 0, v1 = 0;
        for (size_t c = 0; c < 4; ++c) {
            const uint8_t* vertex = at + c * stride;
            const float x = component(layout.attributes[kPosition], vertex, 0), y = component(layout.attributes[kPosition], vertex, 1);
            const float u = component(layout.attributes[kTexCoords], vertex, 0), v = component(layout.attributes[kTexCoords], vertex, 1);
            if (c == 0) q.rect = {x, y, x, y}, u0 = u1 = u, v0 = v1 = v;
            q.rect = join(q.rect, {x, y, x, y});
            u0 = std::fmin(u0, u), u1 = std::fmax(u1, u), v0 = std::fmin(v0, v), v1 = std::fmax(v1, v);
        }
        q.glyph = component(layout.attributes[kFont], at, 0) >= 0;
        q.fill_alpha = component(layout.attributes[kFill], at, 3);
        const bool paged = layout.attributes[kPages].present && component(layout.attributes[kPages], at, 0) >= 0;
        const TextureSize& size = paged ? atlas : loose;
        q.texels_w = (u1 - u0) * static_cast<float>(size.width);
        q.texels_h = (v1 - v0) * static_cast<float>(size.height);
        if (q.glyph && layout.attributes[kOutline].present)
            for (int k = 0; k < 4; ++k) q.outline[k] = component(layout.attributes[kOutline], at, k);
    }
    if (g_bars_frame != draw.frame) g_bars_frame = draw.frame, g_bars.clear(), g_bar_depths.clear();
    const std::vector<Element> elements = find_elements(quads, g_bars);
    if (elements.empty()) return false;

    const std::vector<Body> bodies = read_bodies(draw.frame);
    g_vertices.clear();
    for (const Element& e : elements) {
        const float x = (e.rect.x0 + e.rect.x1) * 0.5f * m.at(0, 0) + m.at(0, 3);
        const float y = (e.rect.y0 + e.rect.y1) * 0.5f * m.at(1, 1) + m.at(1, 3);
        Placed placed;
        if (e.bar >= 0) placed = {true, g_bar_depths[static_cast<size_t>(e.bar)], 0};
        else placed = find_body(x, y, e.text, draw.projection, draw.view, bodies);
        static int logged[2] = {};
        if (logged[placed.found] < 3) {
            ++logged[placed.found];
            if (placed.found)
                logf("Health bars: a %s at %.2f %.2f goes %.1f blocks away, over a mob (%.3f off its middle, %zu bodies drawn)",
                     e.text ? "damage number" : "health bar", x, y, placed.depth, placed.off, bodies.size());
            else
                logf("Health bars: no mob for a %s at %.2f %.2f (%zu bodies drawn)", e.text ? "damage number" : "health bar", x, y,
                     bodies.size());
        }
        // Text that isn't by any mob may be something else of the HUD's.
        if (e.text && !placed.found) continue;
        if (placed.found) g_last_depth = placed.depth;
        Piece piece;
        piece.element = e;
        piece.depth = g_last_depth;
        if (!e.text && e.bar < 0) g_bars.push_back(e.rect), g_bar_depths.push_back(piece.depth);
        piece.first_index = g_vertices.size() / quad_bytes * 6;
        for (size_t i = 0; i < e.count; ++i)
            if (copy_quad(layout, raw.data() + (e.first + i) * quad_bytes, draw)) piece.indices += 6;
        g_pieces.push_back(piece);
    }
    g_layout = &layout;
    return !g_pieces.empty();
}

void draw_in_eyes(const HudDraw& draw) {
    const Layout& layout = *g_layout;
    if (!g_vao) {
        glr.glGenVertexArrays(1, &g_vao);
        glr.glGenBuffers(1, &g_vbo);
        glr.glGenBuffers(1, &g_ibo);
    }
    const size_t quad_count = g_vertices.size() / (static_cast<size_t>(layout.stride) * 4);
    glr.glBindVertexArray(g_vao);
    glr.glBindBuffer(gl::ARRAY_BUFFER, g_vbo);
    glr.glBufferData(gl::ARRAY_BUFFER, static_cast<GLsizeiptr>(g_vertices.size()), g_vertices.data(), gl::DYNAMIC_DRAW);
    for (const Attribute& a : layout.attributes) {
        if (!a.present) continue;
        glr.glEnableVertexAttribArray(a.index);
        const void* offset = reinterpret_cast<const void*>(a.offset);
        if (a.integer) glr.glVertexAttribIPointer(a.index, a.size, a.type, layout.stride, offset);
        else glr.glVertexAttribPointer(a.index, a.size, a.type, a.normalized ? gl::TRUE_ : gl::FALSE_, layout.stride, offset);
    }
    glr.glBindBuffer(0x8893 /* ELEMENT_ARRAY_BUFFER */, g_ibo);
    if (quad_count > g_ibo_quads || std::memcmp(g_ibo_corners, layout.corners, 6) != 0) {
        g_ibo_quads = std::max<size_t>(quad_count * 2, 64);
        std::memcpy(g_ibo_corners, layout.corners, 6);
        std::vector<uint32_t> indices(g_ibo_quads * 6);
        for (size_t i = 0; i < indices.size(); ++i) indices[i] = static_cast<uint32_t>(i / 6 * 4) + layout.corners[i % 6];
        glr.glBufferData(0x8893, static_cast<GLsizeiptr>(indices.size() * 4), indices.data(), gl::DYNAMIC_DRAW);
    }
    for (int e = 0; e < 2; ++e) {
        glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, draw.eye_fbo[e]);
        for (const Piece& piece : g_pieces) {
            if (!piece.indices) continue;
            const Mat4 matrix = place(draw.matrix, draw.projection, draw.eye_from_mono[e], piece.depth);
            glr.glUniformMatrix4fv(draw.matrix_location, 1, gl::FALSE_, matrix.m);
            glr.glDrawElements(gl::TRIANGLES, static_cast<GLsizei>(piece.indices), gl::UNSIGNED_INT,
                               reinterpret_cast<const void*>(piece.first_index * 4));
        }
    }
    glr.glUniformMatrix4fv(draw.matrix_location, 1, gl::FALSE_, draw.matrix.m);
    glr.glBindVertexArray(static_cast<GLuint>(draw.vao));
    glr.glBindBuffer(gl::ARRAY_BUFFER, draw.array_buffer);
}

void draw_rest(const HudDraw& draw) {
    glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, draw.hud_fbo);
    const size_t each = index_size(draw.type), start = reinterpret_cast<uintptr_t>(draw.indices);
    const auto quads = [&](size_t first, size_t end) {
        if (first < end)
            glr.glDrawElements(gl::TRIANGLES, static_cast<GLsizei>((end - first) * 6), draw.type,
                               reinterpret_cast<const void*>(start + first * 6 * each));
    };
    size_t at = 0;
    for (const Piece& piece : g_pieces) {
        quads(at, piece.element.first);
        at = piece.element.first + piece.element.count;
    }
    quads(at, static_cast<size_t>(draw.count) / 6);
}

}  // namespace hvr::world_ui
