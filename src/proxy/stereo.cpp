#include "stereo.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <cstdlib>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <tuple>
#include <utility>
#include <vector>

#include "../core/hand_moves.h"
#include "../core/item_shape.h"
#include "../core/stereo_math.h"
#include "../core/view_cover.h"
#include "census.h"
#include "gaze_cull.h"
#include "gl_hooks.h"
#include "log.h"
#include "vr_scene.h"
#include "view_fill.h"
#include "world_ui.h"

namespace hvr::stereo {

volatile int32_t run_open = 0;

namespace {

// Hytale's SceneData block (uboSceneDataBlock), in floats.
namespace sd {
constexpr int kFirstPersonView = 0, kFirstPersonProjection = 16, kView = 32, kProjection = 48, kViewProjection = 64, kInvView = 80,
              kInvViewProjection = 96, kReprojection = 112, kProjInfos = 128, kCameraPosition = 132,
              kCameraDirection = 136, kSunDir = 168, kSunDirView = 172;
constexpr int kFloatsRead = 176;  // everything we read or rewrite sits below this
constexpr GLsizeiptr kBlockSize = 1312;
}  // namespace sd

constexpr int kUnits = 96;
constexpr int kImageUnits = 16;
constexpr int kUboIndices = 32;
constexpr GLenum kBufferTargets[] = {0x8892, 0x8893, 0x88EB, 0x88EC, 0x8A11, 0x8C2A, 0x8C8E,
                                     0x8F36, 0x8F37, 0x8F3F, 0x90D2, 0x90EE, 0x9192, 0x92C0};
constexpr int kBufferTargetCount = sizeof(kBufferTargets) / sizeof(kBufferTargets[0]);

struct UboBinding {
    GLuint buffer = 0;
    GLintptr offset = 0;
    GLsizeiptr size = -1;  // -1: bound whole (BindBufferBase)
};

struct ImageBinding {
    GLuint texture = 0;
    GLint level = 0;
    GLboolean layered = 0;
    GLint layer = 0;
    GLenum access = 0, format = 0;
};

// Hytale's GL state as this thread's context sees it.
struct Track {
    GLuint program = 0;
    GLuint draw_fb = 0, read_fb = 0;
    int active_unit = 0;
    GLuint tex2d[kUnits] = {};
    GLuint tex2d_array[kUnits] = {};
    uint32_t tex2d_at[kUnits] = {}, tex2d_array_at[kUnits] = {};  // g_texture_deletions when Hytale last bound them
    GLuint tex_buffer[kUnits] = {};
    ImageBinding images[kImageUnits];
    UboBinding ubo[kUboIndices];
    GLuint buffers[kBufferTargetCount] = {};
    GLint vao = -1;  // -1: not seen yet
    // Where the driver is still on the right eye after a doubled draw instead
    // of where Hytale left it (see settle in stereo.h).
    bool held_fb = false;
    int held_ubo = -1;           // uniform buffer index holding one of our eye copies
    GLuint held_ubo_buffer = 0;  // and which one
};
thread_local Track t;

// A deleted texture's name can go to a new one, and then what a unit has bound
// isn't what its name says.
std::atomic<uint32_t> g_texture_deletions{1};

int buffer_slot(GLenum target) {
    for (int i = 0; i < kBufferTargetCount; ++i)
        if (kBufferTargets[i] == target) return i;
    return -1;
}

// --- Textures and their twins ---

struct TextureInfo {
    GLenum target = 0;  // first target it was bound to
    GLuint twin = 0;
    int width = 0, height = 0, depth = 0;
    GLenum format = 0;
    bool twin_failed = false;
    int frame_checked = -1;
    int epoch_checked = -1;
    int image_frame = -1;  // the frame the twin last got what shaders start from (see sync_images)
};
std::vector<TextureInfo> g_textures;
extern int g_frame;
// Bumped whenever Hytale resizes or deletes a texture it draws into (or one
// with a twin). Asking the driver about them makes it wait for the GPU, so
// they're only looked at again after a change (or once in a while, not all in
// the same frame).
std::atomic<int> g_layout_epoch{0};
constexpr int kRecheckFrames = 600;
bool layout_fresh(int frame_checked, int epoch_checked, GLuint name) {
    return frame_checked >= 0 && epoch_checked == g_layout_epoch &&
           g_frame - frame_checked < kRecheckFrames + static_cast<int>(name % 64) * 16;
}
// The textures those are. Hytale makes and drops others (icons, map tiles) all
// the time; looking at everything again for each of them is a hitch.
std::mutex g_watched_mutex;
std::unordered_set<GLuint> g_watched_textures;
void watch_texture(GLuint texture) {
    std::lock_guard lock(g_watched_mutex);
    g_watched_textures.insert(texture);
}

// Where one frame's draw time went (see FrameCost in stereo.h).
FrameCost g_cost;
bool g_shadow_draw = false;  // the draw in flight goes into a shadow map

// Times a look at Hytale's textures or framebuffers.
struct CheckTimer {
    static inline int depth = 0;
    LARGE_INTEGER start{};
    CheckTimer() {
        if (depth++ == 0) QueryPerformanceCounter(&start);
    }
    ~CheckTimer() {
        if (--depth > 0) return;
        LARGE_INTEGER end;
        QueryPerformanceCounter(&end);
        g_cost.check_ticks += end.QuadPart - start.QuadPart;
        ++g_cost.checks;
    }
};

TextureInfo* texture_info(GLuint texture, bool create) {
    if (texture == 0 || texture > 4000000) return nullptr;
    if (texture >= g_textures.size()) {
        if (!create) return nullptr;
        g_textures.resize(texture + 1024);
    }
    return &g_textures[texture];
}

GLuint twin_of(GLuint texture) {
    if (texture == 0 || texture >= g_textures.size()) return 0;
    return g_textures[texture].twin;
}

// --- Framebuffers ---

struct Attachment {
    GLenum point = 0;
    GLint type = 0;  // GL_TEXTURE or GL_RENDERBUFFER
    GLuint name = 0;
    GLint level = 0;
    int width = 0, height = 0;
    GLenum format = 0;
    GLint samples = 0;
    bool operator==(const Attachment& o) const {
        return point == o.point && type == o.type && name == o.name && level == o.level && width == o.width &&
               height == o.height && format == o.format && samples == o.samples;
    }
};

struct FboInfo {
    int frame_checked = -1;
    int epoch_checked = -1;
    bool stereo = false;
    bool occluder = false;  // Hytale's small depth-only target for occlusion culling
    bool shadow = false;    // a shadow map: depth only, and not the size of the picture
    std::vector<Attachment> seen;  // what was attached at the last look, usable or not
    GLuint twin = 0;
    std::vector<Attachment> attachments;
    std::vector<GLuint> twin_renderbuffers;
};
std::unordered_map<GLuint, FboInfo> g_fbos;

// --- Programs ---

enum class PatchKind {
    Projection, InvProjection, View, Reproject, ViewProjection, Corners,
    // Our own light-fix uniforms (see core/light_fix.h).
    LightFix, EyeToCamera, EyeProjection, CameraProjection, EyePosition, ViewCenter, FlatCorners, Crisp, Smooth,
};

struct UniformPatch {
    PatchKind kind;
    GLint location = -1;
    int count = 1;
    int floats_each = 16;
    float mono[16 * 4] = {};
    bool have_mono = false;
};

struct ProgramInfo {
    bool queried = false;
    bool first_person = false;  // compiled with FIRST_PERSON_VIEW (arms and held items)
    GLint node_block = -1;      // uboNodeBlock: the model's bones
    GLint model_matrix = -1;    // uModelMatrix
    GLint scene_block = -1;
    GLint scene_binding = -1;
    GLint scene_size = 0;
    bool images = false;  // reads or writes textures as images
    GLint draw_id = -1;      // uDrawId: which of uEntityDataBuffer's bodies a draw is
    GLint bodies_unit = -1;  // and that buffer texture's unit
    GLint ui_matrix = -1;    // uMVPMatrix, in the program that draws the HUD
    bool world_text = false; // names over players and the like
    bool map_tiles = false;   // draws the squares of Hytale's map
    bool draws_pages = false; // draws the HUD and Hytale's screens, never the world's picture
    int page_units[2] = {-1, -1};  // and the units it takes a whole screen's texture from
    GLint shading = -1;   // uSSAOTexture, in the program that lights the picture
    GLint cull = -1;      // hvrCull: what Hytale skips as hidden (see core/light_fix.h)
    GLint other_hand = -1, held_at = -1;  // hvrOtherHand and hvrHeldAt, for held items' effects
    uint64_t other_hand_serial = 0;       // which g_held_effects they hold; 0 is off, as linked
    std::vector<UniformPatch> patches;
};
std::unordered_map<GLuint, ProgramInfo> g_programs;
GLuint g_shading_texture = 0;  // what the lighting read its shading from, last seen in this frame
int g_shading_frame = -1;
std::mutex g_relink_mutex;
std::vector<GLuint> g_relinked;  // programs linked again since we looked at them
std::unordered_set<GLuint> g_fp_shaders;   // shaders compiled with FIRST_PERSON_VIEW on
std::unordered_set<GLuint> g_fp_programs;  // programs linked from one
float g_fp_model[16] = {};                 // the last uModelMatrix set in a first-person program
// Hytale's particle shaders place first-person particles (a torch's embers,
// an item's effect) with FirstPersonViewMatrix, which Hytale leaves at
// identity. The held item is moved to your hand by its model matrix, which
// particles don't use, so this carries them along: it takes Hytale's own
// first-person space to where the held item was moved.
struct HeldEffects {
    Mat4 view;
    Vec3 at;           // where Hytale holds the item, in that first-person space
    int frame = -100;  // the frame it was last set
};
HeldEffects g_held_effects[2];     // [0] your main hand's, [1] the other's
uint64_t g_held_effects_serial = 1;  // bumped when they change; 0 stands for none

// --- SceneData buffers ---

struct Shadow {
    std::vector<uint8_t> data;
    size_t want = 0;  // how far into the buffer a SceneData block has been read; nothing past it is copied
    size_t size = 0;  // the buffer's, when known
    uint64_t version = 1;
    bool written = false;
    uint8_t* map = nullptr;
    GLintptr map_offset = 0;
    GLsizeiptr map_length = 0;
    bool persistent = false;
};
std::mutex g_shadow_mutex;
std::unordered_map<GLuint, Shadow> g_shadows;  // only buffers seen holding SceneData
int g_verify_left = 3;                         // shadow reads checked against the GPU copy
bool g_readback_only = false;

// Copies what Hytale put in a shadowed buffer, up to where it's of use: mapped
// memory is very slow to read, and Hytale has buffers of many megabytes.
void store(Shadow& shadow, size_t offset, size_t size, const void* data) {
    if (offset >= shadow.want || !size) return;
    size = std::min(size, shadow.want - offset);
    if (shadow.data.size() < offset + size) shadow.data.resize(offset + size);
    std::memcpy(shadow.data.data() + offset, data, size);
    shadow.written = true;
    ++shadow.version;
}

struct Mono {
    Mat4 view, projection, fp_projection;
    Vec3 camera, sun;
    bool valid = false;
};

struct Eye {
    Mat4 projection, view, fp_projection, hand_projection, view_projection, reproject, mvp_fix, view_fix;
    Vec3 camera;
};

struct EyeUbo {
    GLuint buffer[2] = {};
    GLsizeiptr size = 0;
    int frame = -1;
    uint64_t version = 0;
    uint64_t fp_view_serial = 0;  // which FirstPersonViewMatrix the copies hold (0: Hytale's)
};
std::map<std::pair<GLuint, GLintptr>, EyeUbo> g_eye_ubos;

// --- Frame ---

std::atomic<DWORD> g_render_thread{0};
bool g_wanted = false;
EyeSetup g_setup;
Vec3 g_view_offset;  // body offset from the camera, last frame
int g_setup_frame = -100;
int g_frame = 0;
GLsizei g_draw_indices = 0;  // the current draw's vertex or index count
bool g_failed_frame = false;
int g_main_w = 0, g_main_h = 0;    // Hytale's full-resolution 3D target size
int g_shading_w = 0, g_shading_h = 0;  // the size of its shading, once found not to be doubled
int g_window_w = 0, g_window_h = 0;
bool g_composited = false;
bool g_hud_since_composite = false;
bool g_page_drawn = false;   // one of Hytale's full screens (map, chapters) went on the panel this frame
bool g_tiles_drawn = false;  // squares of its map were drawn
Mat4 g_map_view;             // chunks to clip space, as they were
bool g_world_drawn = false;  // something was drawn with Hytale's camera into its 3D targets this frame
int g_stereo_draws = 0, g_composites = 0;
Mono g_mono;
Eye g_eye[2];
bool g_eye_valid = false;
int g_eye_frame = -1;
struct Previous {
    Mat4 projection, view;
    Mat4 mono_view;  // Hytale's own
    Vec3 camera;
    bool valid = false;
} g_previous[2];
EyeTarget g_eye_targets[2];
EyeTarget g_hud;
std::string g_last_problem;

// The virtual back buffer: while it's on, Hytale's window drawing (framebuffer
// 0) goes here instead, at the headset's resolution, and we scale it down to
// the real window at swap.
EyeTarget g_vfb;
bool g_vfb_on = false;

GLuint real_fb(GLuint fb) { return fb == 0 && g_vfb_on ? g_vfb.fbo() : fb; }

void settle_fb() {
    if (!t.held_fb) return;
    t.held_fb = false;
    glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, real_fb(t.draw_fb));
}

void settle_ubo() {
    if (t.held_ubo < 0) return;
    const GLuint index = static_cast<GLuint>(t.held_ubo);
    const UboBinding& b = t.ubo[index];
    t.held_ubo = -1;
    if (b.size < 0)
        glr.glBindBufferBase(gl::UNIFORM_BUFFER, index, b.buffer);
    else
        glr.glBindBufferRange(gl::UNIFORM_BUFFER, index, b.buffer, b.offset, b.size);
    glr.glBindBuffer(gl::UNIFORM_BUFFER, t.buffers[buffer_slot(gl::UNIFORM_BUFFER)]);
}

// The draw in flight.
// WorldText is a name drawn over the finished picture, with Hytale's camera.
enum class Kind { Mono, Target, Composite, Hud, WorldText };
struct Pending {
    Kind kind = Kind::Mono;
    ProgramInfo* program = nullptr;
    GLint ubo_index = -1;
    EyeUbo* eye_ubo = nullptr;
    int first = 0;  // the eye drawn first
    GLuint restore_units[kUnits];
    int restore_unit_count = 0;
    int restore_images[kImageUnits];
    int restore_image_count = 0;
    GLint blend[4] = {};
    bool blend_changed = false;
    int again = 0;  // draws left after the second
} g_pending;

struct Stats {
    int frames = 0, wanted = 0, stale_setup = 0, failed = 0, no_targets = 0, composited = 0, stereo = 0, no_draws = 0;
    long long draw_ticks = 0, draws = 0, doubled = 0, runs = 0, in_runs = 0;
    float smoothed_max = 0;  // the most the steady view sat off Hytale's camera
    int at_gaze = 0;         // frames Hytale drew what's where you look, not what its camera faces
    float turned_max = 0;    // the most Hytale's camera was turned from your gaze, radians
    int filled = 0;          // frames with part of your view filled in (see view_fill.h)
} g_stats;

void problem(const char* text) {
    if (g_last_problem == text) return;
    g_last_problem = text;
    logf("Stereo: %s", text);
}

bool on_render_thread() { return GetCurrentThreadId() == g_render_thread.load(); }

void clear_errors() {
    for (int i = 0; i < 16 && glr.glGetError() != 0; ++i) {
    }
}

// Hytale's render resolution: its G-buffer once seen, else the window. What's
// made from the picture (shadows and corners, glow) can be any part of that.
bool main_size_match(int w, int h) {
    const int mw = g_main_w ? g_main_w : g_window_w, mh = g_main_h ? g_main_h : g_window_h;
    return same_picture_shape(w, h, mw, mh) || (w == g_shading_w && h == g_shading_h && w > 0);
}

void restore_texture_binding(int unit) {
    glr.glActiveTexture(gl::TEXTURE0 + unit);
    glr.glBindTexture(gl::TEXTURE_2D, t.tex2d[unit]);
    glr.glBindTexture(gl::TEXTURE_2D_ARRAY, t.tex2d_array[unit]);
    glr.glActiveTexture(gl::TEXTURE0 + t.active_unit);
}

int texture_level_param(GLuint texture, GLenum target, GLint level, GLenum pname) {
    GLint value = 0;
    if (glr.glGetTextureLevelParameteriv) {
        glr.glGetTextureLevelParameteriv(texture, level, pname, &value);
    } else {
        glr.glBindTexture(target, texture);
        glr.glGetTexLevelParameteriv(target, level, pname, &value);
        restore_texture_binding(t.active_unit);
    }
    return value;
}

GLenum texture_target(GLuint texture) {
    TextureInfo* info = texture_info(texture, true);
    if (!info) return 0;
    if (!info->target && glr.glGetTextureParameteriv) {
        GLint target = 0;
        glr.glGetTextureParameteriv(texture, gl::TEXTURE_TARGET, &target);
        clear_errors();
        info->target = static_cast<GLenum>(target);
    }
    return info->target ? info->target : gl::TEXTURE_2D;
}

void pick_format(GLenum internal, GLenum& format, GLenum& type) {
    switch (internal) {
        case 0x81A5: case 0x81A6: case 0x81A7: case 0x8CAC:
            format = gl::DEPTH_COMPONENT, type = gl::FLOAT;
            return;
        case 0x88F0:
            format = gl::DEPTH_STENCIL, type = gl::UNSIGNED_INT_24_8;
            return;
        case 0x8CAD:
            format = gl::DEPTH_STENCIL, type = gl::FLOAT_32_UNSIGNED_INT_24_8_REV;
            return;
        case 0x8232: case 0x8234: case 0x8236: case 0x8238: case 0x823A: case 0x823C: case 0x8D70: case 0x8D76:
        case 0x8D7C: case 0x8D71: case 0x8D77: case 0x8D7D:
            format = gl::RED_INTEGER, type = gl::UNSIGNED_INT;
            return;
        case 0x8231: case 0x8233: case 0x8235: case 0x8237: case 0x8239: case 0x823B: case 0x8D82: case 0x8D88:
        case 0x8D8E: case 0x8D83: case 0x8D89: case 0x8D8F:
            format = gl::RED_INTEGER, type = 0x1404;  // INT
            return;
        default:
            format = gl::RGBA, type = gl::UNSIGNED_BYTE;
    }
}

// The lighting read its shading from this texture. If only the left eye has
// it, targets of its size are doubled from the next frame on: the right eye
// would see the left's shadows, off by the distance between the eyes.
void learn_shading_size(GLuint texture) {
    static GLuint checked = 0;
    static int checked_epoch = -1;
    if (!texture || (texture < g_textures.size() && g_textures[texture].twin)) return;
    if (checked == texture && checked_epoch == g_layout_epoch) return;
    checked = texture;
    checked_epoch = g_layout_epoch;
    if (texture_target(texture) != gl::TEXTURE_2D) return;
    const int w = texture_level_param(texture, gl::TEXTURE_2D, 0, gl::TEXTURE_WIDTH);
    const int h = texture_level_param(texture, gl::TEXTURE_2D, 0, gl::TEXTURE_HEIGHT);
    logf("Stereo: only the left eye had shading (%dx%d, while Hytale renders at %dx%d)", w, h, g_main_w, g_main_h);
    // Tiny ones are what Hytale binds with shading off.
    if (w < 32 || h < 32 || (w == g_shading_w && h == g_shading_h)) return;
    g_shading_w = w;
    g_shading_h = h;
    ++g_layout_epoch;  // look at all targets again
}

// Makes (or checks) the right eye's copy of a 2D or 2D-array texture.
GLuint ensure_twin(GLuint texture) {
    TextureInfo* info = texture_info(texture, true);
    if (!info) return 0;
    if (info->twin && (info->frame_checked == g_frame || layout_fresh(info->frame_checked, info->epoch_checked, texture)))
        return info->twin;
    // A copy that failed is tried again once Hytale resizes the texture.
    if (!info->twin && info->twin_failed && layout_fresh(info->frame_checked, info->epoch_checked, texture)) return 0;
    CheckTimer timer;
    watch_texture(texture);
    info->frame_checked = g_frame;
    info->epoch_checked = g_layout_epoch;
    const GLenum target = texture_target(texture);
    if (target != gl::TEXTURE_2D && target != gl::TEXTURE_2D_ARRAY) return 0;
    const int width = texture_level_param(texture, target, 0, gl::TEXTURE_WIDTH);
    const int height = texture_level_param(texture, target, 0, gl::TEXTURE_HEIGHT);
    const int depth = target == gl::TEXTURE_2D_ARRAY ? texture_level_param(texture, target, 0, gl::TEXTURE_DEPTH) : 1;
    const GLenum format = static_cast<GLenum>(texture_level_param(texture, target, 0, gl::TEXTURE_INTERNAL_FORMAT));
    if (info->twin && info->width == width && info->height == height && info->depth == depth && info->format == format)
        return info->twin;
    if (info->twin) {
        glr.glDeleteTextures(1, &info->twin);
        info->twin = 0;
    }
    if (width <= 0 || height <= 0 || depth <= 0) return 0;
    if (info->twin_failed && info->width == width && info->height == height && info->depth == depth &&
        info->format == format)
        return 0;
    info->twin_failed = false;
    // Resizing level 0 leaves the old, bigger mip levels behind; a full chain
    // for the new size is all storage can hold.
    int max_levels = 1;
    for (int size = width > height ? width : height; size > 1; size /= 2) ++max_levels;
    int levels = 1;
    while (levels < max_levels && texture_level_param(texture, target, levels, gl::TEXTURE_WIDTH) > 0) ++levels;

    // Read the sampling parameters from the original, then build the copy.
    const GLenum params[] = {gl::TEXTURE_MIN_FILTER, gl::TEXTURE_MAG_FILTER, gl::TEXTURE_WRAP_S, gl::TEXTURE_WRAP_T,
                             gl::TEXTURE_COMPARE_MODE, gl::TEXTURE_COMPARE_FUNC, gl::TEXTURE_BASE_LEVEL,
                             gl::TEXTURE_MAX_LEVEL};
    GLint values[8] = {};
    glr.glBindTexture(target, texture);
    for (int i = 0; i < 8; ++i) glr.glGetTexParameteriv(target, params[i], &values[i]);
    GLuint twin = 0;
    glr.glGenTextures(1, &twin);
    glr.glBindTexture(target, twin);
    clear_errors();
    if (target == gl::TEXTURE_2D && glr.glTexStorage2D) {
        glr.glTexStorage2D(target, levels, format, width, height);
    } else if (target == gl::TEXTURE_2D_ARRAY && glr.glTexStorage3D) {
        glr.glTexStorage3D(target, levels, format, width, height, depth);
    } else {
        GLenum f = 0, ty = 0;
        pick_format(format, f, ty);
        for (int level = 0, w = width, h = height; level < levels; ++level, w = w > 1 ? w / 2 : 1, h = h > 1 ? h / 2 : 1) {
            if (target == gl::TEXTURE_2D)
                glr.glTexImage2D(target, level, static_cast<GLint>(format), w, h, 0, f, ty, nullptr);
            else
                glr.glTexImage3D(target, level, static_cast<GLint>(format), w, h, depth, 0, f, ty, nullptr);
        }
    }
    for (int i = 0; i < 8; ++i) glr.glTexParameteri(target, params[i], values[i]);
    const GLenum error = glr.glGetError();
    restore_texture_binding(t.active_unit);
    if (error != 0) {
        glr.glDeleteTextures(1, &twin);
        info->twin_failed = true;
        info->width = width;
        info->height = height;
        info->depth = depth;
        info->format = format;
        logf("Stereo: couldn't copy texture %u (%dx%d format 0x%X, error 0x%X)", texture, width, height, format, error);
        return 0;
    }
    info->twin = twin;
    info->width = width;
    info->height = height;
    info->depth = depth;
    info->format = format;
    return twin;
}

GLint attachment_param(GLenum target, GLenum point, GLenum pname) {
    GLint value = 0;
    glr.glGetFramebufferAttachmentParameteriv(target, point, pname, &value);
    return value;
}

bool read_attachments(GLenum target, std::vector<Attachment>& out) {
    out.clear();
    static GLint max_color = 0;
    if (!max_color) {
        glr.glGetIntegerv(gl::MAX_COLOR_ATTACHMENTS, &max_color);
        if (max_color <= 0 || max_color > 16) max_color = 8;
    }
    for (int i = 0; i < max_color + 2; ++i) {
        const GLenum point = i < max_color ? gl::COLOR_ATTACHMENT0 + i : (i == max_color ? gl::DEPTH_ATTACHMENT : gl::STENCIL_ATTACHMENT);
        Attachment a;
        a.point = point;
        a.type = attachment_param(target, point, gl::FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE);
        if (a.type == 0) continue;
        a.name = static_cast<GLuint>(attachment_param(target, point, gl::FRAMEBUFFER_ATTACHMENT_OBJECT_NAME));
        if (a.type == static_cast<GLint>(gl::TEXTURE)) {
            a.level = attachment_param(target, point, gl::FRAMEBUFFER_ATTACHMENT_TEXTURE_LEVEL);
            if (attachment_param(target, point, gl::FRAMEBUFFER_ATTACHMENT_TEXTURE_LAYER) != 0 ||
                attachment_param(target, point, gl::FRAMEBUFFER_ATTACHMENT_TEXTURE_CUBE_MAP_FACE) != 0)
                return false;
            if (texture_target(a.name) != gl::TEXTURE_2D) return false;
            a.width = texture_level_param(a.name, gl::TEXTURE_2D, a.level, gl::TEXTURE_WIDTH);
            a.height = texture_level_param(a.name, gl::TEXTURE_2D, a.level, gl::TEXTURE_HEIGHT);
            a.format = static_cast<GLenum>(texture_level_param(a.name, gl::TEXTURE_2D, a.level, gl::TEXTURE_INTERNAL_FORMAT));
            a.samples = texture_level_param(a.name, gl::TEXTURE_2D, a.level, gl::TEXTURE_SAMPLES);
        } else if (a.type == static_cast<GLint>(gl::RENDERBUFFER)) {
            if (!glr.glGetNamedRenderbufferParameteriv) return false;
            GLint value = 0;
            glr.glGetNamedRenderbufferParameteriv(a.name, gl::RENDERBUFFER_WIDTH, &value);
            a.width = value;
            glr.glGetNamedRenderbufferParameteriv(a.name, gl::RENDERBUFFER_HEIGHT, &value);
            a.height = value;
            glr.glGetNamedRenderbufferParameteriv(a.name, gl::RENDERBUFFER_INTERNAL_FORMAT, &value);
            a.format = static_cast<GLenum>(value);
            glr.glGetNamedRenderbufferParameteriv(a.name, gl::RENDERBUFFER_SAMPLES, &value);
            a.samples = value;
        } else {
            return false;
        }
        out.push_back(a);
    }
    return !out.empty();
}

void destroy_twin_fbo(FboInfo& info) {
    if (info.twin) glr.glDeleteFramebuffers(1, &info.twin);
    if (!info.twin_renderbuffers.empty())
        glr.glDeleteRenderbuffers(static_cast<GLsizei>(info.twin_renderbuffers.size()), info.twin_renderbuffers.data());
    info.twin = 0;
    info.twin_renderbuffers.clear();
}

// Builds the right eye's framebuffer. fb must be bound to DRAW right now.
bool build_twin_fbo(GLuint fb, FboInfo& info) {
    GLenum draw_buffers[16];
    GLint max_draw = 8;
    glr.glGetIntegerv(0x8824 /* MAX_DRAW_BUFFERS */, &max_draw);
    if (max_draw <= 0 || max_draw > 16) max_draw = 8;
    for (int i = 0; i < max_draw; ++i) {
        GLint value = 0;
        glr.glGetIntegerv(gl::DRAW_BUFFER0 + i, &value);
        draw_buffers[i] = static_cast<GLenum>(value);
    }
    glr.glGenFramebuffers(1, &info.twin);
    glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, info.twin);
    for (size_t i = 0; i < info.attachments.size(); ++i) {
        const Attachment& a = info.attachments[i];
        // A depth-stencil texture attached to both points goes on once.
        if (a.point == gl::STENCIL_ATTACHMENT) {
            bool shared = false;
            for (const Attachment& other : info.attachments)
                if (other.point == gl::DEPTH_ATTACHMENT && other.name == a.name && other.type == a.type) shared = true;
            if (shared) continue;
        }
        GLenum point = a.point;
        if (a.point == gl::DEPTH_ATTACHMENT) {
            for (const Attachment& other : info.attachments)
                if (other.point == gl::STENCIL_ATTACHMENT && other.name == a.name && other.type == a.type)
                    point = gl::DEPTH_STENCIL_ATTACHMENT;
        }
        if (a.type == static_cast<GLint>(gl::TEXTURE)) {
            const GLuint twin = ensure_twin(a.name);
            if (!twin) return false;
            glr.glFramebufferTexture2D(gl::DRAW_FRAMEBUFFER, point, gl::TEXTURE_2D, twin, a.level);
        } else {
            GLuint rb = 0;
            glr.glGenRenderbuffers(1, &rb);
            glr.glBindRenderbuffer(gl::RENDERBUFFER, rb);
            if (a.samples > 0)
                glr.glRenderbufferStorageMultisample(gl::RENDERBUFFER, a.samples, a.format, a.width, a.height);
            else
                glr.glRenderbufferStorage(gl::RENDERBUFFER, a.format, a.width, a.height);
            info.twin_renderbuffers.push_back(rb);
            glr.glFramebufferRenderbuffer(gl::DRAW_FRAMEBUFFER, point, gl::RENDERBUFFER, rb);
        }
    }
    glr.glDrawBuffers(max_draw, draw_buffers);
    const bool complete = glr.glCheckFramebufferStatus(gl::DRAW_FRAMEBUFFER) == gl::FRAMEBUFFER_COMPLETE;
    glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, fb);
    if (!complete) logf("Stereo: the right eye's copy of framebuffer %u is incomplete", fb);
    return complete;
}

// Whether fb (bound to target right now) is one of Hytale's full-screen
// 3D targets, building its twin on first sight each frame.
FboInfo* classify(GLenum target, GLuint fb) {
    if (fb == 0) return nullptr;
    FboInfo& info = g_fbos[fb];
    if (info.frame_checked == g_frame || layout_fresh(info.frame_checked, info.epoch_checked, fb))
        return info.stereo ? &info : nullptr;
    CheckTimer timer;
    info.frame_checked = g_frame;
    info.epoch_checked = g_layout_epoch;
    settle_fb();  // what's bound is about to be examined
    std::vector<Attachment> now;
    bool usable = read_attachments(target, now);
    int colors = 0;
    bool depth = false;
    for (const Attachment& a : now) {
        if (a.samples > 0) usable = false;
        if (a.point == gl::DEPTH_ATTACHMENT) depth = true;
        if (a.point >= gl::COLOR_ATTACHMENT0 && a.point < gl::COLOR_ATTACHMENT0 + 16) ++colors;
    }
    // The G-buffer (several colors plus depth) fixes the render resolution.
    if (usable && colors >= 3 && depth && !now.empty() && (now[0].width != g_main_w || now[0].height != g_main_h)) {
        g_main_w = now[0].width;
        g_main_h = now[0].height;
        logf("Stereo: Hytale renders at %dx%d", g_main_w, g_main_h);
    }
    info.occluder = now.size() == 1 && now[0].point == gl::DEPTH_ATTACHMENT &&
                    now[0].type == static_cast<GLint>(gl::TEXTURE) && now[0].width <= 1024 && now[0].height <= 512;
    for (const Attachment& a : now) {
        if (!main_size_match(a.width, a.height)) usable = false;
        if (a.type == static_cast<GLint>(gl::TEXTURE)) watch_texture(a.name);
    }
    info.seen = now;
    info.shadow = !usable && !info.occluder && now.size() == 1 && now[0].point == gl::DEPTH_ATTACHMENT;
    if (!usable) {
        info.stereo = false;
        // Something made from what's in view that both eyes would share shows
        // up in the wrong place in one of them: say what isn't doubled.
        static std::vector<std::pair<int, int>> logged;
        if (g_wanted && g_main_w && colors > 0 && !now.empty() && logged.size() < 16) {
            const std::pair<int, int> size{now[0].width, now[0].height};
            if (std::find(logged.begin(), logged.end(), size) == logged.end()) {
                logged.push_back(size);
                logf("Stereo: both eyes share a %dx%d target (format 0x%X)", size.first, size.second, now[0].format);
            }
        }
        return nullptr;
    }
    if (info.twin && now == info.attachments) {
        info.stereo = true;
        return &info;
    }
    destroy_twin_fbo(info);
    info.attachments = now;
    if (target != gl::DRAW_FRAMEBUFFER) {
        // Twins are built while the framebuffer is bound for drawing.
        glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, fb);
        info.stereo = build_twin_fbo(fb, info);
        glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, real_fb(t.draw_fb));
    } else {
        info.stereo = build_twin_fbo(fb, info);
    }
    if (!info.stereo) destroy_twin_fbo(info);
    return info.stereo ? &info : nullptr;
}

// --- Programs ---

ProgramInfo& program_info(GLuint program) {
    {
        std::lock_guard lock(g_relink_mutex);
        for (GLuint relinked : g_relinked) g_programs.erase(relinked);
        g_relinked.clear();
    }
    ProgramInfo& info = g_programs[program];
    if (info.queried) return info;
    info.queried = true;
    GLint blocks = 0;
    glr.glGetProgramiv(program, gl::ACTIVE_UNIFORM_BLOCKS, &blocks);
    for (GLint i = 0; i < blocks; ++i) {
        char name[128] = {};
        glr.glGetActiveUniformBlockName(program, static_cast<GLuint>(i), sizeof(name), nullptr, name);
        if (std::strcmp(name, "uboNodeBlock") == 0) info.node_block = i;
        if (std::strcmp(name, "uboSceneDataBlock") != 0) continue;
        info.scene_block = i;
        glr.glGetActiveUniformBlockiv(program, static_cast<GLuint>(i), gl::UNIFORM_BLOCK_BINDING, &info.scene_binding);
        glr.glGetActiveUniformBlockiv(program, static_cast<GLuint>(i), gl::UNIFORM_BLOCK_DATA_SIZE, &info.scene_size);
    }
    {
        std::lock_guard lock(g_relink_mutex);
        info.first_person = g_fp_programs.count(program) > 0;
        info.cull = glr.glGetUniformLocation(program, "hvrCull");
        info.other_hand = glr.glGetUniformLocation(program, "hvrOtherHand");
        info.held_at = glr.glGetUniformLocation(program, "hvrHeldAt");
        if (info.first_person) info.model_matrix = glr.glGetUniformLocation(program, "uModelMatrix");
    }
    info.shading = glr.glGetUniformLocation(program, "uSSAOTexture");
    info.draw_id = glr.glGetUniformLocation(program, "uDrawId");
    const GLint bodies = glr.glGetUniformLocation(program, "uEntityDataBuffer");
    if (bodies >= 0 && info.draw_id >= 0) {
        GLfloat unit = -1;
        glr.glGetUniformfv(program, bodies, &unit);
        info.bodies_unit = static_cast<GLint>(unit);
    }
    if (glr.glGetUniformLocation(program, "uFontTexture") >= 0) {
        if (glr.glGetUniformLocation(program, "uMaskTexture") >= 0)
            info.ui_matrix = glr.glGetUniformLocation(program, "uMVPMatrix");
        else
            info.world_text = glr.glGetUniformLocation(program, "uFogParams") >= 0;
    }
    info.map_tiles = glr.glGetUniformLocation(program, "uTileOriginChunks") >= 0;
    // Noesis, which Hytale's newer screens (map, chapters) are made with, names its uniforms like this.
    info.draws_pages = info.ui_matrix >= 0 || glr.glGetUniformLocation(program, "cbuffer0_vs") >= 0;
    if (info.draws_pages) {
        int found = 0;
        for (const char* name : {"uTexture", "pattern", "image"}) {
            const GLint sampler = glr.glGetUniformLocation(program, name);
            if (sampler < 0 || found == 2) continue;
            GLfloat unit = -1;
            glr.glGetUniformfv(program, sampler, &unit);
            info.page_units[found++] = static_cast<int>(unit);
        }
    }
    GLint uniforms = 0;
    glr.glGetProgramiv(program, gl::ACTIVE_UNIFORMS, &uniforms);
    for (GLint i = 0; i < uniforms; ++i) {
        char name[128] = {};
        GLint size = 0;
        GLenum type = 0;
        glr.glGetActiveUniform(program, static_cast<GLuint>(i), sizeof(name), nullptr, &size, &type, name);
        if (type >= 0x904C /* IMAGE_1D */ && type <= 0x906C /* UNSIGNED_INT_IMAGE_2D_MULTISAMPLE_ARRAY */)
            info.images = true;
        if (char* bracket = std::strchr(name, '[')) {
            if (std::strcmp(bracket, "[0]") != 0) continue;
            *bracket = 0;
        }
        struct Known {
            const char* name;
            PatchKind kind;
            GLenum type;
            int size;
        };
        static const Known known[] = {
            {"uProjectionMatrix", PatchKind::Projection, gl::FLOAT_MAT4, 1},
            {"uInvProjectionMatrix", PatchKind::InvProjection, gl::FLOAT_MAT4, 1},
            {"uViewMatrix", PatchKind::View, gl::FLOAT_MAT4, 1},
            {"uReprojectMatrix", PatchKind::Reproject, gl::FLOAT_MAT4, 1},
            {"uMVPMatrix", PatchKind::ViewProjection, gl::FLOAT_MAT4, 1},
            {"uViewProjectionMatrix", PatchKind::ViewProjection, gl::FLOAT_MAT4, 1},
            {"uSunMVPMatrix", PatchKind::ViewProjection, gl::FLOAT_MAT4, 1},
            {"uFarCorners", PatchKind::Corners, gl::FLOAT_VEC3, 4},
            {"hvrLightFix", PatchKind::LightFix, gl::FLOAT, 1},
            {"hvrSmooth", PatchKind::Smooth, gl::FLOAT, 1},
            {"hvrCrisp", PatchKind::Crisp, gl::FLOAT, 1},
            {"hvrFlatCorners", PatchKind::FlatCorners, gl::FLOAT, 1},
            {"hvrEyeToCamera", PatchKind::EyeToCamera, gl::FLOAT_MAT4, 1},
            {"hvrEyeProjection", PatchKind::EyeProjection, gl::FLOAT_MAT4, 1},
            {"hvrCameraProjection", PatchKind::CameraProjection, gl::FLOAT_MAT4, 1},
            {"hvrEyePosition", PatchKind::EyePosition, gl::FLOAT_VEC3, 1},
            {"hvrViewCenter", PatchKind::ViewCenter, gl::FLOAT_VEC3, 1},
        };
        for (const Known& k : known) {
            if (std::strcmp(name, k.name) != 0 || type != k.type || size != k.size) continue;
            UniformPatch patch;
            patch.kind = k.kind;
            patch.location = glr.glGetUniformLocation(program, k.name);
            patch.count = k.size;
            patch.floats_each = k.type == gl::FLOAT_MAT4 ? 16 : (k.type == gl::FLOAT ? 1 : 3);
            if (patch.location >= 0) info.patches.push_back(patch);
        }
    }
    return info;
}

// --- Camera ---

Mat4 mat_at(const float* f) {
    Mat4 m;
    std::memcpy(m.m, f, sizeof(m.m));
    return m;
}

bool read_mono(const float* f, Mono& mono) {
    mono.view = mat_at(f + sd::kView);
    mono.projection = mat_at(f + sd::kProjection);
    mono.fp_projection = mat_at(f + sd::kFirstPersonProjection);
    mono.camera = {f[sd::kCameraPosition], f[sd::kCameraPosition + 1], f[sd::kCameraPosition + 2]};
    mono.sun = {f[sd::kSunDir], f[sd::kSunDir + 1], f[sd::kSunDir + 2]};
    // Sanity: a perspective projection and a pure rotation, as Hytale has today.
    const Mat4& p = mono.projection;
    if (std::fabs(p.at(3, 2) + 1.0f) > 1e-3f || std::fabs(p.at(3, 3)) > 1e-3f || p.at(0, 0) < 0.05f) return false;
    const Mat4& v = mono.view;
    for (int r = 0; r < 3; ++r) {
        const Vec3 row{v.at(r, 0), v.at(r, 1), v.at(r, 2)};
        if (std::fabs(length(row) - 1.0f) > 0.02f) return false;
    }
    if (std::fabs(v.at(0, 3)) + std::fabs(v.at(1, 3)) + std::fabs(v.at(2, 3)) > 1e-2f) return false;
    mono.valid = true;
    return true;
}

// From the session's head space (meters, Hytale's axes, relative to where the
// camera sits) to Hytale's camera-relative world: scaled, then moved by the
// body offset.
Mat4 to_camera(Mat4 m, Vec3 body) {
    const float s = g_setup.world_scale;
    m.at(0, 3) = m.at(0, 3) * s + body.x;
    m.at(1, 3) = m.at(1, 3) * s + body.y;
    m.at(2, 3) = m.at(2, 3) * s + body.z;
    return m;
}

// Where the view sits instead of Hytale's camera: a filter that follows the
// camera's steady motion (level plus velocity, so walking doesn't lag) and
// smooths out what wobbles around it. Updated once a frame.
// How far the steady view may sit from Hytale's camera. Further than this and
// your hands and hits visibly land away from where you see them.
constexpr float kSteadyReach = 0.12f;

struct Steady {
    bool valid = false;
    int frame = -1;
    Vec3 level, velocity, offset;
    float reach = kSteadyReach;  // more while you hold on to a block, and just after
    LARGE_INTEGER at{};
} g_steady;

Vec3 steady_offset(const Vec3& camera, bool current) {
    // Without the steady view, it still eases back after a hold.
    const float rest = g_setup.steady ? kSteadyReach : 0.0f;
    if (g_setup.world_locked || (!g_setup.steady && !g_setup.holding && g_steady.reach <= 0)) {
        g_steady.valid = false;
        g_steady.offset = {};
        g_steady.reach = rest;
        return {};
    }
    // Until this frame's camera is known, stay where last frame left off.
    if (!current && g_steady.frame != g_frame) return g_steady.offset;
    LARGE_INTEGER now, frequency;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&frequency);
    if (g_steady.frame != g_frame) {
        const float dt =
            static_cast<float>(now.QuadPart - g_steady.at.QuadPart) / static_cast<float>(frequency.QuadPart);
        const bool stale = !g_steady.valid || g_frame - g_steady.frame > 5 || dt <= 0 || dt > 0.25f;
        if (g_setup.holding) {
            // Where the hand puts it.
            g_steady.level = g_setup.held_at - g_setup.hold_hand -
                             Vec3{g_setup.anchor.x, g_setup.lift, g_setup.anchor.z};
            g_steady.velocity = {};
            g_steady.reach = kHoldReach;
        } else if (stale) {
            g_steady.level = camera;
            g_steady.velocity = {};
            g_steady.reach = rest;
        } else {
            g_steady.reach = reach_after_hold(g_steady.reach, rest, dt);
            const float a = 1.0f - std::exp(-dt / 0.07f);   // position
            const float b = 1.0f - std::exp(-dt / 0.25f);   // velocity
            const Vec3 predicted = g_steady.level + g_steady.velocity * dt;
            const Vec3 level = predicted + (camera - predicted) * a;
            g_steady.velocity = g_steady.velocity + ((level - g_steady.level) * (1.0f / dt) - g_steady.velocity) * b;
            g_steady.level = level;
        }
        g_steady.valid = true;
        g_steady.frame = g_frame;
        g_steady.at = now;
    }
    // A teleport or a sudden stop against a wall: don't drift far from the camera.
    Vec3 offset = g_steady.level - camera;
    const float away = length(offset);
    g_stats.smoothed_max = std::fmax(g_stats.smoothed_max, away);
    if (away > g_steady.reach) {
        offset = offset * (g_steady.reach / away);
        g_steady.level = camera + offset;
    }
    g_steady.offset = offset;
    return offset;
}

// How far a view fixed to a spot in the world may be from Hytale's camera (world
// units) before the camera must have been moved. Walking away catches up at 2.
constexpr float kLockedReach = 4.0f;

// gl_Position.z *= 0.55 in Hytale's first-person shaders.
constexpr float kFirstPersonDepth = 0.55f;

// `current`: with this frame's camera, not last frame's.
void compute_eyes(const Mono& mono, bool current) {
    const float s = g_setup.world_scale;
    const Vec3 steady = steady_offset(mono.camera, current);
    // Uses this frame's camera, so a world-locked view doesn't trail the character.
    // Through a portal the camera lands far from the spot the view was fixed to,
    // which only moves along at the end of the frame.
    const float away_x = g_setup.anchor.x - mono.camera.x, away_z = g_setup.anchor.z - mono.camera.z;
    const bool moved_away = g_setup.world_locked && away_x * away_x + away_z * away_z > kLockedReach * kLockedReach;
    const Vec3 body = moved_away ? Vec3{0, g_setup.lift, 0}
                      : g_setup.world_locked
                          ? Vec3{g_setup.anchor.x - mono.camera.x, g_setup.lift, g_setup.anchor.z - mono.camera.z}
                          : Vec3{g_setup.anchor.x + steady.x, g_setup.lift + steady.y, g_setup.anchor.z + steady.z};
    g_view_offset = body;
    const Mat4 mono_vp_inverse = inverse(mono.projection * mono.view);
    const Mat4 mono_view_inverse = inverse_rigid(mono.view);
    for (int e = 0; e < 2; ++e) {
        Eye& eye = g_eye[e];
        eye.view = inverse_rigid(to_camera(g_setup.head * g_setup.eye_to_head[e], body));
        eye.projection = eye_projection(g_setup.headset_projection[e], mono.projection);
        Mat4 eye_from_head = inverse_rigid(g_setup.eye_to_head[e]);
        for (int r = 0; r < 3; ++r) eye_from_head.at(r, 3) *= s;
        eye.hand_projection = eye.projection * eye_from_head;
        if (!g_setup.show_arms && !g_setup.hytale_hand) {
            // Everything drawn with this matrix lands at w = 0, which the GPU clips away.
            eye.fp_projection = Mat4{};
            for (int r = 0; r < 4; ++r) eye.fp_projection.at(r, r) = 0;
        } else if (g_setup.hytale_hand) {
            // Hytale squashes first-person depth so items never dip into walls. In
            // your hand an item is really there, so it goes behind what's in front of it.
            eye.fp_projection = eye.hand_projection;
            for (int c = 0; c < 4; ++c) eye.fp_projection.at(2, c) /= kFirstPersonDepth;
        } else {
            eye.fp_projection = eye_projection(g_setup.headset_projection[e], mono.fp_projection) * eye_from_head;
        }
        eye.view_projection = eye.projection * eye.view;
        eye.camera = mono.camera;
        const Previous& prev = g_previous[e];
        if (prev.valid)
            eye.reproject = prev.projection * prev.view * translation(mono.camera - prev.camera) * inverse_rigid(eye.view);
        else
            eye.reproject = eye.projection;
        eye.mvp_fix = eye.view_projection * mono_vp_inverse;
        eye.view_fix = eye.view * mono_view_inverse;
    }
    g_eye_valid = true;
    g_eye_frame = g_frame;
}

void write_mat(float* f, int at, const Mat4& m) { std::memcpy(f + at, m.m, sizeof(m.m)); }

// Reads the first part of a SceneData block straight from the GPU.
bool read_back(GLuint buffer, GLintptr offset, float* out) {
    const GLsizeiptr bytes = sd::kFloatsRead * sizeof(float);
    if (glr.glGetNamedBufferSubData) {
        glr.glGetNamedBufferSubData(buffer, offset, bytes, out);
    } else {
        glr.glBindBuffer(gl::COPY_READ_BUFFER, buffer);
        glr.glGetBufferSubData(gl::COPY_READ_BUFFER, offset, bytes, out);
        glr.glBindBuffer(gl::COPY_READ_BUFFER, t.buffers[buffer_slot(gl::COPY_READ_BUFFER)]);
    }
    return glr.glGetError() == 0;
}

bool read_shadow(GLuint buffer, GLintptr offset, float* out, uint64_t& version) {
    std::lock_guard lock(g_shadow_mutex);
    Shadow& shadow = g_shadows[buffer];  // shadowed from now on
    const size_t at = static_cast<size_t>(offset), bytes = sd::kFloatsRead * sizeof(float);
    shadow.want = std::max(shadow.want, at + bytes);
    const size_t map_offset = static_cast<size_t>(shadow.map_offset);
    if (shadow.persistent && shadow.map && map_offset < shadow.want) {
        // Persistently mapped: Hytale writes straight through the pointer.
        const size_t length = std::min(static_cast<size_t>(shadow.map_length), shadow.want - map_offset);
        if (!shadow.written || shadow.data.size() < map_offset + length ||
            std::memcmp(shadow.data.data() + map_offset, shadow.map, length) != 0)
            store(shadow, map_offset, length, shadow.map);
    }
    if (!shadow.written || shadow.data.size() < at + bytes) return false;
    const uint8_t* block = shadow.data.data() + at;
    // All zeros: Hytale filled this block before it was shadowed.
    if (std::all_of(block, block + bytes, [](uint8_t byte) { return byte == 0; })) return false;
    std::memcpy(out, block, bytes);
    version = shadow.version;
    return true;
}

// Brings the eye copies of a SceneData block up to date for this draw.
EyeUbo* refresh_scene(GLuint buffer, GLintptr offset, GLsizeiptr size) {
    EyeUbo& ubo = g_eye_ubos[{buffer, offset}];
    float f[sd::kFloatsRead];
    uint64_t version = 0;
    bool from_shadow = !g_readback_only && read_shadow(buffer, offset, f, version);
    if (from_shadow && ubo.frame == g_frame && ubo.version == version) return &ubo;
    if (!from_shadow && ubo.frame == g_frame) return &ubo;
    if (from_shadow && g_verify_left > 0) {
        float gpu[sd::kFloatsRead];
        --g_verify_left;
        if (read_back(buffer, offset, gpu) && std::memcmp(gpu, f, sizeof(f)) != 0) {
            logf("Stereo: the camera block we track differs from the GPU's; reading it back each frame instead");
            g_readback_only = true;
            from_shadow = false;
        }
    }
    if (!from_shadow && !read_back(buffer, offset, f)) return nullptr;
    Mono mono;
    if (!read_mono(f, mono)) {
        problem("Hytale's camera block doesn't look like we expect; showing the big screen this frame");
        g_failed_frame = true;
        return nullptr;
    }
    g_mono = mono;
    compute_eyes(mono, true);

    if (ubo.size != size) {
        settle_ubo();
        if (ubo.buffer[0]) glr.glDeleteBuffers(2, ubo.buffer);
        glr.glGenBuffers(2, ubo.buffer);
        for (GLuint b : ubo.buffer) {
            glr.glBindBuffer(gl::COPY_WRITE_BUFFER, b);
            glr.glBufferData(gl::COPY_WRITE_BUFFER, size, nullptr, gl::DYNAMIC_DRAW);
        }
        ubo.size = size;
    }
    glr.glBindBuffer(gl::COPY_READ_BUFFER, buffer);
    for (int e = 0; e < 2; ++e) {
        const Eye& eye = g_eye[e];
        float out[sd::kFloatsRead];
        std::memcpy(out, f, sizeof(out));
        write_mat(out, sd::kFirstPersonProjection, eye.fp_projection);
        write_mat(out, sd::kView, eye.view);
        write_mat(out, sd::kProjection, eye.projection);
        write_mat(out, sd::kViewProjection, eye.view_projection);
        write_mat(out, sd::kInvView, inverse_rigid(eye.view));
        write_mat(out, sd::kInvViewProjection, inverse(eye.view_projection));
        write_mat(out, sd::kReprojection, eye.reproject);
        proj_infos(eye.projection, out + sd::kProjInfos);
        out[sd::kCameraDirection] = -eye.view.at(2, 0);
        out[sd::kCameraDirection + 1] = -eye.view.at(2, 1);
        out[sd::kCameraDirection + 2] = -eye.view.at(2, 2);
        const Vec3 sun_view = transform_direction(eye.view, mono.sun);
        out[sd::kSunDirView] = sun_view.x;
        out[sd::kSunDirView + 1] = sun_view.y;
        out[sd::kSunDirView + 2] = sun_view.z;
        // GPU copy first (keeps anything Hytale's shaders wrote into the block),
        // then our camera fields on top.
        glr.glBindBuffer(gl::COPY_WRITE_BUFFER, ubo.buffer[e]);
        glr.glCopyBufferSubData(gl::COPY_READ_BUFFER, gl::COPY_WRITE_BUFFER, offset, 0, size);
        const int from = sd::kFirstPersonProjection, to = sd::kCameraPosition;
        glr.glBufferSubData(gl::COPY_WRITE_BUFFER, from * 4, (to - from) * 4, out + from);
        glr.glBufferSubData(gl::COPY_WRITE_BUFFER, sd::kCameraDirection * 4, 16, out + sd::kCameraDirection);
        glr.glBufferSubData(gl::COPY_WRITE_BUFFER, sd::kSunDirView * 4, 16, out + sd::kSunDirView);
    }
    glr.glBindBuffer(gl::COPY_READ_BUFFER, t.buffers[buffer_slot(gl::COPY_READ_BUFFER)]);
    glr.glBindBuffer(gl::COPY_WRITE_BUFFER, t.buffers[buffer_slot(gl::COPY_WRITE_BUFFER)]);
    ubo.frame = g_frame;
    ubo.version = from_shadow ? version : 0;
    ubo.fp_view_serial = 0;  // just copied from Hytale's block
    return &ubo;
}

bool held_effects_fresh(int i) { return g_setup.hytale_hand && g_frame - g_held_effects[i].frame <= 2; }

// Puts the held item's move into the eye copies' FirstPersonViewMatrix, so
// first-person particles follow the item into your hand instead of staying in
// front of your face. Back to Hytale's identity once no item has been moved
// for a couple of frames.
void sync_fp_particle_view(EyeUbo& ubo) {
    const bool main = held_effects_fresh(0), other = held_effects_fresh(1);
    // The item in your main hand, or else the other one.
    const uint64_t want = main || other ? g_held_effects_serial * 4 + main + 2 * other : 0;
    if (ubo.fp_view_serial == want) return;
    const Mat4 view = main ? g_held_effects[0].view : other ? g_held_effects[1].view : Mat4{};
    for (GLuint b : ubo.buffer) {
        glr.glBindBuffer(gl::COPY_WRITE_BUFFER, b);
        glr.glBufferSubData(gl::COPY_WRITE_BUFFER, sd::kFirstPersonView * 4, sizeof(view.m), view.m);
    }
    glr.glBindBuffer(gl::COPY_WRITE_BUFFER, t.buffers[buffer_slot(gl::COPY_WRITE_BUFFER)]);
    ubo.fp_view_serial = want;
}

// With an item in each hand, the effects' shaders sort out whose is whose (see
// add_held_effects_fix).
void sync_other_hand(ProgramInfo& info) {
    if (info.other_hand < 0 || info.held_at < 0) return;
    const bool both = held_effects_fresh(0) && held_effects_fresh(1);
    const uint64_t want = both ? g_held_effects_serial : 0;
    if (info.other_hand_serial == want) return;
    info.other_hand_serial = want;
    const Vec3 a = g_held_effects[0].at, b = g_held_effects[1].at;
    const GLfloat at[8] = {a.x, a.y, a.z, 1, b.x, b.y, b.z, both ? 1.0f : 0.0f};
    glr.glUniform4fv(info.held_at, 2, at);
    if (both) glr.glUniformMatrix4fv(info.other_hand, 1, gl::FALSE_, g_held_effects[1].view.m);
}

void bind_eye_ubo(const Pending& p, int eye) {
    const GLuint buffer = p.eye_ubo->buffer[eye];
    if (t.held_ubo == p.ubo_index && t.held_ubo_buffer == buffer) return;
    if (t.held_ubo != p.ubo_index) settle_ubo();
    glr.glBindBufferRange(gl::UNIFORM_BUFFER, static_cast<GLuint>(p.ubo_index), buffer, 0, p.eye_ubo->size);
    // Binding a range also moves the plain binding, which Hytale uploads through.
    glr.glBindBuffer(gl::UNIFORM_BUFFER, t.buffers[buffer_slot(gl::UNIFORM_BUFFER)]);
    t.held_ubo = p.ubo_index;
    t.held_ubo_buffer = buffer;
}

void fetch_mono(GLuint program, UniformPatch& patch) {
    for (int i = 0; i < patch.count; ++i) glr.glGetUniformfv(program, patch.location + i, patch.mono + i * patch.floats_each);
    patch.have_mono = true;
}

void set_patches(ProgramInfo& info, int eye) {
    const Eye& e = g_eye[eye];
    if (info.shading >= 0 && g_shading_frame != g_frame) {
        GLfloat unit = -1;
        glr.glGetUniformfv(t.program, info.shading, &unit);
        if (unit >= 0 && unit < kUnits) {
            g_shading_texture = t.tex2d[static_cast<int>(unit)];
            g_shading_frame = g_frame;
            learn_shading_size(g_shading_texture);
        }
    }
    for (UniformPatch& patch : info.patches) {
        if (!patch.have_mono) fetch_mono(t.program, patch);
        if (patch.kind == PatchKind::Corners) {
            Vec3 mono[4], out[4];
            for (int i = 0; i < 4; ++i) mono[i] = {patch.mono[i * 3], patch.mono[i * 3 + 1], patch.mono[i * 3 + 2]};
            if (!eye_corners(mono, g_mono.projection, g_mono.view, e.projection, e.view, out).ok) continue;
            float values[12];
            for (int i = 0; i < 4; ++i) {
                values[i * 3] = out[i].x;
                values[i * 3 + 1] = out[i].y;
                values[i * 3 + 2] = out[i].z;
            }
            glr.glUniform3fv(patch.location, 4, values);
            continue;
        }
        if (patch.kind == PatchKind::LightFix) {
            glr.glUniform1f(patch.location, 1.0f);
            continue;
        }
        if (patch.kind == PatchKind::Smooth) {
            glr.glUniform1f(patch.location, g_setup.smooth_shading ? 1.0f : 0.0f);
            continue;
        }
        if (patch.kind == PatchKind::Crisp) {
            glr.glUniform1f(patch.location, g_setup.crisp_shadows ? 1.0f : 0.0f);
            continue;
        }
        if (patch.kind == PatchKind::FlatCorners) {
            glr.glUniform1f(patch.location, g_setup.corner_shading ? 0.0f : 1.0f);
            continue;
        }
        if (patch.kind == PatchKind::EyePosition) {
            const Mat4 at = inverse_rigid(e.view);
            const float position[3] = {at.at(0, 3), at.at(1, 3), at.at(2, 3)};
            glr.glUniform3fv(patch.location, 1, position);
            continue;
        }
        if (patch.kind == PatchKind::ViewCenter) {
            // From the picture's middle to straight ahead, in texture coordinates.
            const float center[3] = {e.projection.at(0, 2) * 0.5f, e.projection.at(1, 2) * 0.5f, 0};
            glr.glUniform3fv(patch.location, 1, center);
            continue;
        }
        const Mat4 x = mat_at(patch.mono);
        Mat4 value = x;
        switch (patch.kind) {
            case PatchKind::Projection:
                if (!is_perspective(x)) continue;
                value = eye_projection(g_setup.headset_projection[eye], x);
                break;
            case PatchKind::InvProjection:
                value = inverse(eye_projection(g_setup.headset_projection[eye], inverse(x)));
                break;
            case PatchKind::View:
                value = e.view_fix * x;
                break;
            case PatchKind::Reproject:
                value = e.reproject;
                break;
            case PatchKind::ViewProjection:
                if (!is_perspective(x)) continue;
                value = e.mvp_fix * x;
                break;
            case PatchKind::EyeToCamera:
                value = inverse_rigid(e.view_fix);
                break;
            case PatchKind::EyeProjection:
                value = e.projection;
                break;
            case PatchKind::CameraProjection:
                value = g_mono.projection;
                break;
            default:
                continue;
        }
        glr.glUniformMatrix4fv(patch.location, 1, gl::FALSE_, value.m);
    }
}

void restore_patches(ProgramInfo& info) {
    for (UniformPatch& patch : info.patches) {
        if (patch.floats_each == 16)
            glr.glUniformMatrix4fv(patch.location, patch.count, gl::FALSE_, patch.mono);
        else if (patch.floats_each == 1)
            glr.glUniform1f(patch.location, patch.mono[0]);
        else
            glr.glUniform3fv(patch.location, patch.count, patch.mono);
    }
}

// Shaders can write textures directly, as images. Hytale sorts water, glass and
// particles that way: each pixel keeps a short list of the see-through things
// drawn there, emptied every frame. The right eye's lists have to be emptied
// too, or it goes on showing water that has long been behind something else.
// after_clear_texture repeats Hytale's clears. Lists emptied some way we don't
// see are copied from Hytale's before the frame's first draw into them.
void sync_images() {
    if (!glr.glBindImageTexture) return;
    for (const ImageBinding& image : t.images) {
        if (!image.texture) continue;
        const bool had_twin = twin_of(image.texture) != 0;
        const GLuint twin = ensure_twin(image.texture);
        TextureInfo* info = texture_info(image.texture, false);
        if (!twin || !info || info->image_frame == g_frame) continue;
        info->image_frame = g_frame;
        static bool logged = false;
        if (!glr.glCopyImageSubData) {
            if (!logged) logf("Stereo: can't copy Hytale's see-through lists for the right eye");
            logged = true;
            continue;
        }
        const GLenum target = info->target;
        if (!had_twin) {
            // Copying needs complete textures, which whole-number ones aren't
            // with the default filter.
            for (GLuint texture : {image.texture, twin}) {
                glr.glBindTexture(target, texture);
                glr.glTexParameteri(target, gl::TEXTURE_MIN_FILTER, gl::NEAREST);
                glr.glTexParameteri(target, gl::TEXTURE_MAG_FILTER, gl::NEAREST);
            }
            restore_texture_binding(t.active_unit);
        }
        if (glr.glMemoryBarrier) glr.glMemoryBarrier(0xFFFFFFFFu);
        if (!logged) clear_errors();
        glr.glCopyImageSubData(image.texture, target, image.level, 0, 0, 0, twin, target, image.level, 0, 0, 0,
                               info->width >> image.level, info->height >> image.level, info->depth);
        if (!logged) logf("Stereo: copied Hytale's see-through lists for the right eye (error 0x%X)", glr.glGetError());
        logged = true;
    }
}

void remap_textures(Pending& p) {
    p.restore_unit_count = 0;
    for (int unit = 0; unit < kUnits; ++unit) {
        const GLuint a = twin_of(t.tex2d[unit]), b = twin_of(t.tex2d_array[unit]);
        if (!a && !b) continue;
        glr.glActiveTexture(gl::TEXTURE0 + unit);
        if (a) glr.glBindTexture(gl::TEXTURE_2D, a);
        if (b) glr.glBindTexture(gl::TEXTURE_2D_ARRAY, b);
        p.restore_units[p.restore_unit_count++] = static_cast<GLuint>(unit);
    }
    if (p.restore_unit_count) glr.glActiveTexture(gl::TEXTURE0 + t.active_unit);
    p.restore_image_count = 0;
    if (!glr.glBindImageTexture || !p.program || !p.program->images) return;
    for (int unit = 0; unit < kImageUnits; ++unit) {
        const ImageBinding& image = t.images[unit];
        if (!image.texture) continue;
        const GLuint twin = ensure_twin(image.texture);
        if (!twin) continue;
        glr.glBindImageTexture(static_cast<GLuint>(unit), twin, image.level, image.layered, image.layer, image.access,
                               image.format);
        p.restore_images[p.restore_image_count++] = unit;
    }
}

void restore_textures(Pending& p) {
    for (int i = 0; i < p.restore_unit_count; ++i) {
        const int unit = static_cast<int>(p.restore_units[i]);
        glr.glActiveTexture(gl::TEXTURE0 + unit);
        glr.glBindTexture(gl::TEXTURE_2D, t.tex2d[unit]);
        glr.glBindTexture(gl::TEXTURE_2D_ARRAY, t.tex2d_array[unit]);
    }
    if (p.restore_unit_count) glr.glActiveTexture(gl::TEXTURE0 + t.active_unit);
    for (int i = 0; i < p.restore_image_count; ++i) {
        const int unit = p.restore_images[i];
        const ImageBinding& image = t.images[unit];
        glr.glBindImageTexture(static_cast<GLuint>(unit), image.texture, image.level, image.layered, image.layer,
                               image.access, image.format);
    }
    p.restore_unit_count = p.restore_image_count = 0;
}

bool samples_stereo_texture() {
    for (int unit = 0; unit < kUnits; ++unit)
        if (twin_of(t.tex2d[unit])) return true;
    return false;
}

// Whether a draw of the HUD takes from a texture as big as the picture. Units
// the program doesn't use may still hold the world's.
bool shows_page(const ProgramInfo& info) {
    for (int unit : info.page_units)
        if (unit >= 0 && unit < kUnits && twin_of(t.tex2d[unit])) return true;
    return false;
}

// Blend, scissor and rasterizer-discard state as Hytale sets it, so draws
// don't have to ask the driver (each question makes it wait for the GPU).
// The first answers are checked against the driver; any mismatch goes back
// to asking.
constexpr GLenum kDepthClamp = 0x864F;
struct Caps {
    bool blend = false, scissor = false, discard = false, depth_clamp = false;
    GLenum blend_func[4] = {gl::ONE, 0 /* ZERO */, gl::ONE, 0};
} g_caps;
int g_cap_checks = 400;
bool g_caps_trusted = true;

bool* tracked_cap(GLenum cap) {
    switch (cap) {
        case gl::BLEND: return &g_caps.blend;
        case gl::SCISSOR_TEST: return &g_caps.scissor;
        case 0x8C89 /* RASTERIZER_DISCARD */: return &g_caps.discard;
        case kDepthClamp: return &g_caps.depth_clamp;
        default: return nullptr;
    }
}

bool g_depth_clamp = false;  // we turned it on
void release_depth_clamp() {
    if (!g_depth_clamp) return;
    g_depth_clamp = false;
    if (!g_caps.depth_clamp) glr.glDisable(kDepthClamp);
}

bool cap_enabled(GLenum cap) {
    bool* tracked = tracked_cap(cap);
    if (!tracked || !g_caps_trusted) return glr.glIsEnabled(cap) != 0;
    if (g_cap_checks > 0) {
        --g_cap_checks;
        const bool real = glr.glIsEnabled(cap) != 0;
        if (real != *tracked) {
            logf("Stereo: GL state 0x%X wasn't where we tracked it; asking the driver from now on", cap);
            g_caps_trusted = false;
            return real;
        }
    }
    return *tracked;
}

void blend_funcs(GLint out[4]) {
    if (!g_caps_trusted || g_cap_checks > 0) {
        GLint real[4];
        glr.glGetIntegerv(gl::BLEND_SRC_RGB, &real[0]);
        glr.glGetIntegerv(gl::BLEND_DST_RGB, &real[1]);
        glr.glGetIntegerv(gl::BLEND_SRC_ALPHA, &real[2]);
        glr.glGetIntegerv(gl::BLEND_DST_ALPHA, &real[3]);
        if (g_caps_trusted) {
            --g_cap_checks;
            for (int i = 0; i < 4; ++i)
                if (static_cast<GLenum>(real[i]) != g_caps.blend_func[i]) {
                    logf("Stereo: blend state wasn't where we tracked it; asking the driver from now on");
                    g_caps_trusted = false;
                    break;
                }
        }
        for (int i = 0; i < 4; ++i) out[i] = real[i];
        return;
    }
    for (int i = 0; i < 4; ++i) out[i] = static_cast<GLint>(g_caps.blend_func[i]);
}

// Clears one of our own targets, whatever masks and scissor Hytale left on.
void clear_ours(GLuint fbo, bool color, bool depth_stencil) {
    settle_fb();
    const bool scissor = cap_enabled(gl::SCISSOR_TEST);
    GLboolean color_mask[4];
    GLboolean depth_mask = 1;
    GLint stencil_mask = -1;
    glr.glGetBooleanv(gl::COLOR_WRITEMASK, color_mask);
    glr.glGetBooleanv(gl::DEPTH_WRITEMASK, &depth_mask);
    glr.glGetIntegerv(gl::STENCIL_WRITEMASK, &stencil_mask);
    glr.glDisable(gl::SCISSOR_TEST);
    glr.glColorMask(1, 1, 1, 1);
    glr.glDepthMask(1);
    glr.glStencilMask(0xFFFFFFFFu);
    glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, fbo);
    const float zero[4] = {0, 0, 0, 0};
    if (color) glr.glClearBufferfv(gl::COLOR, 0, zero);
    if (depth_stencil) glr.glClearBufferfi(gl::DEPTH_STENCIL, 0, 1.0f, 0);
    glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, real_fb(t.draw_fb));
    glr.glStencilMask(static_cast<GLuint>(stencil_mask));
    glr.glDepthMask(depth_mask);
    glr.glColorMask(color_mask[0], color_mask[1], color_mask[2], color_mask[3]);
    if (scissor) glr.glEnable(gl::SCISSOR_TEST);
}

bool targets_ready() {
    return g_eye_targets[0].fbo() && g_eye_targets[1].fbo() && g_hud.fbo() && g_eye_targets[0].width() == g_window_w &&
           g_eye_targets[0].height() == g_window_h;
}

void begin_composite() {
    if (!g_composited) {
        clear_ours(g_eye_targets[1].fbo(), false, true);
        clear_ours(g_hud.fbo(), true, true);
    }
    g_composited = true;
    g_hud_since_composite = false;
    ++g_composites;
}

// Copies the window's back buffer (the left eye, as Hytale just drew it).
void copy_left_eye() {
    const bool scissor = cap_enabled(gl::SCISSOR_TEST);
    glr.glDisable(gl::SCISSOR_TEST);
    glr.glBindFramebuffer(gl::READ_FRAMEBUFFER, real_fb(0));
    glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, g_eye_targets[0].fbo());
    glr.glBlitFramebuffer(0, 0, g_window_w, g_window_h, 0, 0, g_window_w, g_window_h, gl::COLOR_BUFFER_BIT, gl::NEAREST);
    glr.glBindFramebuffer(gl::READ_FRAMEBUFFER, real_fb(t.read_fb));
    glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, real_fb(t.draw_fb));
    if (scissor) glr.glEnable(gl::SCISSOR_TEST);
}

// --- Runs of draws ---

DrawBatch g_batch;
Pending g_run;  // what the run's draws share
GLenum g_run_mode = 0;
bool g_follow_uniforms = false;             // writing down what Hytale sets, for runs
std::atomic<bool> g_forget_uniforms{false};  // another thread may have set some

void follow_uniforms(bool on) {
    if (on == g_follow_uniforms) return;
    g_follow_uniforms = on;
    g_batch.forget_uniforms();
}

// Makes the calls a run wrote down.
struct RunCalls {
    bool ranges = false;
    void vertex_array(GLuint name) { glr.glBindVertexArray(name); }
    void range(int index, const UniformRange& r) {
        ranges = true;
        if (r.size < 0)
            glr.glBindBufferBase(gl::UNIFORM_BUFFER, static_cast<GLuint>(index), r.buffer);
        else
            glr.glBindBufferRange(gl::UNIFORM_BUFFER, static_cast<GLuint>(index), r.buffer,
                                  static_cast<GLintptr>(r.offset), static_cast<GLsizeiptr>(r.size));
    }
    void uniform(GLint location, UniformKind kind, const uint32_t* value) {
        const auto* f = reinterpret_cast<const GLfloat*>(value);
        const auto* i = reinterpret_cast<const GLint*>(value);
        switch (kind) {
            case UniformKind::Matrix4: glr.glUniformMatrix4fv(location, 1, gl::FALSE_, f); break;
            case UniformKind::F1: glr.glUniform1f(location, f[0]); break;
            case UniformKind::F2: glr.glUniform2f(location, f[0], f[1]); break;
            case UniformKind::F3: glr.glUniform3fv(location, 1, f); break;
            case UniformKind::F4: glr.glUniform4f(location, f[0], f[1], f[2], f[3]); break;
            case UniformKind::I1: glr.glUniform1i(location, i[0]); break;
            case UniformKind::I2: glr.glUniform2i(location, i[0], i[1]); break;
            case UniformKind::I3: glr.glUniform3i(location, i[0], i[1], i[2]); break;
            case UniformKind::I4: glr.glUniform4i(location, i[0], i[1], i[2], i[3]); break;
            case UniformKind::U1: glr.glUniform1ui(location, value[0]); break;
            case UniformKind::U3: glr.glUniform3ui(location, value[0], value[1], value[2]); break;
            case UniformKind::AttributeF2: glr.glVertexAttrib2f(static_cast<GLuint>(location), f[0], f[1]); break;
            case UniformKind::AttributeI2: glr.glVertexAttribI2i(static_cast<GLuint>(location), i[0], i[1]); break;
            default: break;
        }
    }
};

// What ended the runs, for the log. Names are string constants or never freed.
std::unordered_map<std::string_view, int> g_run_ends;

std::string take_run_ends() {
    std::vector<std::pair<int, std::string_view>> ends;
    for (const auto& [why, count] : g_run_ends) ends.push_back({count, why});
    g_run_ends.clear();
    std::sort(ends.begin(), ends.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::string text;
    for (size_t i = 0; i < ends.size() && i < 6; ++i)
        text += (i ? ", " : "") + std::string(ends[i].second) + " " + std::to_string(ends[i].first);
    return text;
}

}  // namespace

// --- Session side ---

void set_eyes(const EyeSetup& setup) {
    g_render_thread = GetCurrentThreadId();
    g_setup = setup;
    g_setup_frame = g_frame;
    g_wanted = true;
    follow_uniforms(setup.batch_draws && guards_ready());
    // Fresh poses for loose uniforms even before this frame's camera block shows up.
    if (g_mono.valid) compute_eyes(g_mono, false);
    gaze_cull::set(setup.draw_at_gaze && g_mono.valid, setup.head, g_mono.projection);
}

void disable() {
    g_wanted = false;
    gaze_cull::set(false, g_setup.head, g_mono.projection);
    follow_uniforms(false);
}
bool wanted() { return g_wanted; }

bool active() {
    return g_wanted && !g_failed_frame && g_setup_frame >= g_frame - 1 && on_render_thread() && targets_ready();
}

void settle() {
    end_run("settling");
    settle_fb();
    settle_ubo();
}

GLuint hud_fbo_this_frame() { return g_composited ? g_hud.fbo() : 0; }

Vec3 view_offset() { return g_view_offset; }

bool engine_camera(Mat4& view, Vec3& forward, Vec3& position) {
    if (!g_mono.valid) return false;
    position = g_mono.camera;
    view = g_mono.view;
    forward = {-view.at(2, 0), -view.at(2, 1), -view.at(2, 2)};
    return true;
}

Mat4 engine_projection() { return g_mono.projection; }

// Where the held item was drawn this frame (see FrameResult).
struct ItemTarget {
    int frame = -1;
    GLuint fbo[2] = {};
    int width = 0, height = 0;
    GLint depth_func = 0;
} g_item_target;

// Without a held item, your hands share the depth of the world itself: the
// G-buffer, whatever Hytale draws there first.
void note_world_depth() {
    if (g_item_target.frame == g_frame) return;
    const auto info = g_fbos.find(t.draw_fb);
    if (info == g_fbos.end() || !info->second.twin) return;
    int colors = 0;
    const Attachment* depth = nullptr;
    for (const Attachment& a : info->second.attachments) {
        if (a.point == gl::DEPTH_ATTACHMENT || a.point == gl::DEPTH_STENCIL_ATTACHMENT) depth = &a;
        if (a.point >= gl::COLOR_ATTACHMENT0 && a.point < gl::COLOR_ATTACHMENT0 + 16) ++colors;
    }
    if (colors < 3 || !depth || depth->width != g_main_w || depth->height != g_main_h) return;
    g_item_target.frame = g_frame;
    g_item_target.fbo[0] = t.draw_fb;
    g_item_target.fbo[1] = info->second.twin;
    g_item_target.width = depth->width;
    g_item_target.height = depth->height;
    // Nearer is smaller, unless Hytale ever turns its depth around.
    g_item_target.depth_func = g_mono.projection.at(2, 2) < 0 ? static_cast<GLint>(gl::LEQUAL) : 0x0206 /* GEQUAL */;
}
// Which of Hytale's hands drew an item (0 its left, 1 its right): this frame,
// and the last finished one. Both means one in each hand, like two daggers.
bool g_item_sides[2] = {}, g_item_sides_last[2] = {};
bool g_both_logged = false;
bool offhand_item() { return g_item_sides_last[0] && g_item_sides_last[1]; }

// Held items turned around from the menu, by model (index count): 1 spun
// about the handle, 2 end to end.
std::map<int, int> g_item_fixes;
std::string g_item_fixes_text;
bool g_item_fixes_changed = false;
int g_held_model = 0, g_held_model_frame = -1000;

bool g_held_slender = false;

int held_item_model() { return g_frame - g_held_model_frame < 30 ? g_held_model : 0; }
bool held_item_slender() { return held_item_model() != 0 && g_held_slender; }

void set_item_fixes(const std::string& fixes) {
    if (fixes == g_item_fixes_text) return;
    g_item_fixes_text = fixes;
    g_item_fixes.clear();
    size_t at = 0;
    while (at < fixes.size()) {
        size_t end = fixes.find(',', at);
        if (end == std::string::npos) end = fixes.size();
        const std::string pair = fixes.substr(at, end - at);
        const size_t colon = pair.find(':');
        if (colon != std::string::npos) {
            const int model = std::atoi(pair.substr(0, colon).c_str()), how = std::atoi(pair.substr(colon + 1).c_str());
            if (model > 0 && how > 0) g_item_fixes[model] = how;
        }
        at = end + 1;
    }
    g_item_fixes_changed = true;
}


namespace {
void forget_deleted_textures();
void forget_deleted_buffers();
}

// Hytale drew what's where the head points last frame, wherever its camera faced.
static bool g_drawn_at_gaze = false;

// Puts back what Hytale left out of your view while its camera is turned to
// your hand's target.
static void fill_view(const FrameResult& result) {
    if (!g_eye_valid || g_eye_frame != g_frame || !g_mono.valid) {
        g_drawn_at_gaze = false;
        return;
    }
    view_fill::Frame frame;
    frame.number = g_frame;
    frame.width = result.width;
    frame.height = result.height;
    for (int e = 0; e < 2; ++e) {
        frame.fbo[e] = result.eye_fbo[e];
        frame.eye_projection[e] = g_eye[e].projection;
        frame.eye_view[e] = g_eye[e].view;
    }
    frame.camera_projection = g_mono.projection;
    frame.camera_view = g_mono.view;
    frame.camera = g_mono.camera;
    const Vec3 gaze = transform_direction(g_setup.head, {0, 0, -1});
    const Vec3 forward{-g_mono.view.at(2, 0), -g_mono.view.at(2, 1), -g_mono.view.at(2, 2)};
    frame.turned = std::acos(std::clamp(dot(normalize(gaze), normalize(forward)), -1.0f, 1.0f));
    g_stats.turned_max = std::fmax(g_stats.turned_max, frame.turned);
    // Hytale already drew what's where you look: nothing to fill in.
    const int faced = gaze_cull::take_turned();
    g_drawn_at_gaze = faced > 0;
    if (faced > 0) ++g_stats.at_gaze;
    else if (view_fill::step(frame)) ++g_stats.filled;
    static bool logged = false;
    if (!logged) {
        logged = true;
        const auto degrees = [](float scale) { return 2 * std::atan(1 / scale) * 57.29578f; };
        const Mat4 &camera = g_mono.projection, &eye = g_eye[0].projection;
        logf("View: Hytale's camera sees %.0f by %.0f degrees, each of your eyes %.0f by %.0f",
             degrees(camera.at(0, 0)), degrees(camera.at(1, 1)), degrees(eye.at(0, 0)), degrees(eye.at(1, 1)));
    }
}

EyeReport eye_report() {
    EyeReport report;
    if (!g_previous[0].valid || !g_previous[1].valid) return report;
    for (int e = 0; e < 2; ++e) {
        report.view[e] = g_previous[e].view;
        report.projection[e] = g_previous[e].projection;
    }
    report.camera_view = g_previous[0].mono_view;
    report.camera = g_previous[0].camera;
    const bool seen = g_shading_texture && g_shading_texture < g_textures.size() && g_frame - g_shading_frame <= 1;
    if (!seen || !g_textures[g_shading_texture].twin) {
        logf("Stereo: no shading to save: texture %u, seen %d frames ago, right eye's %u", g_shading_texture,
             g_frame - g_shading_frame, g_shading_texture < g_textures.size() ? g_textures[g_shading_texture].twin : 0);
        return report;
    }
    const TextureInfo& info = g_textures[g_shading_texture];
    report.shading[0] = g_shading_texture;
    report.shading[1] = info.twin;
    report.shading_width = info.width;
    report.shading_height = info.height;
    return report;
}

bool g_boat_wanted = false, g_boat_found = false;
Mat4 g_boat;

void want_boat(bool wanted) { g_boat_wanted = wanted; }

bool own_boat(Mat4& body) {
    if (g_boat_found) body = g_boat;
    return g_boat_found;
}

FrameResult end_frame(int window_w, int window_h) {
    g_render_thread = GetCurrentThreadId();
    forget_deleted_textures();
    forget_deleted_buffers();
    FrameResult result;
    for (int i = 0; i < 2; ++i) g_item_sides_last[i] = g_item_sides[i], g_item_sides[i] = false;
    release_depth_clamp();
    if (g_item_target.frame == g_frame && g_item_target.fbo[0] && g_item_target.fbo[1] && g_eye_valid) {
        result.item_depth = true;
        for (int e = 0; e < 2; ++e) {
            result.item_fbo[e] = g_item_target.fbo[e];
            result.item_projection[e] = g_eye[e].hand_projection;
        }
        result.item_width = g_item_target.width;
        result.item_height = g_item_target.height;
        result.item_depth_func = g_item_target.depth_func;
    }
    if (g_composited && active()) {
        result.stereo = true;
        for (int e = 0; e < 2; ++e) {
            result.eye_texture[e] = g_eye_targets[e].texture();
            result.eye_fbo[e] = g_eye_targets[e].fbo();
        }
        result.hud_texture = g_hud.texture();
        result.hud_fbo = g_hud.fbo();
        result.page = g_page_drawn;
        result.map_tiles = g_tiles_drawn;
        result.map_view = g_map_view;
        result.width = g_window_w;
        result.height = g_window_h;
        fill_view(result);
    }
    if (g_eye_valid && g_eye_frame == g_frame) {
        for (int e = 0; e < 2; ++e) {
            g_previous[e].projection = g_eye[e].projection;
            g_previous[e].view = g_eye[e].view;
            g_previous[e].mono_view = g_mono.view;
            g_previous[e].camera = g_eye[e].camera;
            g_previous[e].valid = true;
        }
    } else {
        for (Previous& p : g_previous) p.valid = false;
    }
    static int logged = 0;
    if (result.stereo && logged < 1) {
        ++logged;
        logf("Stereo: first frame in the world (%d doubled draws, %d composites)", g_stereo_draws, g_composites);
    }

    // Counts for the periodic log line, to see why frames weren't per eye.
    ++g_stats.frames;
    if (g_wanted) ++g_stats.wanted;
    if (g_wanted && g_setup_frame < g_frame - 1) ++g_stats.stale_setup;
    if (g_failed_frame) ++g_stats.failed;
    if (g_wanted && !targets_ready()) ++g_stats.no_targets;
    if (g_composited) ++g_stats.composited;
    if (result.stereo) ++g_stats.stereo;
    if (g_stereo_draws == 0 && g_wanted) ++g_stats.no_draws;

    g_boat_found = g_boat_wanted && world_ui::find_boat(g_frame, g_boat);
    ++g_frame;
    g_failed_frame = false;
    g_composited = false;
    g_hud_since_composite = false;
    g_world_drawn = false;
    g_page_drawn = g_tiles_drawn = false;
    g_stereo_draws = g_composites = 0;
    g_window_w = window_w;
    g_window_h = window_h;
    if (g_wanted && window_w > 0 && window_h > 0) {
        bool ok = g_eye_targets[0].resize(window_w, window_h) && g_eye_targets[1].resize(window_w, window_h) &&
                  g_hud.resize(window_w, window_h);
        if (!ok) problem("couldn't make the eye textures");
    }
    return result;
}

// --- Hooks ---

void on_bind_texture(GLenum target, GLuint texture) {
    if (on_render_thread())
        if (TextureInfo* info = texture_info(texture, true))
            if (!info->target) info->target = target;
    if (t.active_unit < 0 || t.active_unit >= kUnits) return;
    if (target == gl::TEXTURE_2D) {
        t.tex2d[t.active_unit] = texture;
        t.tex2d_at[t.active_unit] = g_texture_deletions;
    } else if (target == gl::TEXTURE_2D_ARRAY) {
        t.tex2d_array[t.active_unit] = texture;
        t.tex2d_array_at[t.active_unit] = g_texture_deletions;
    }
    else if (target == 0x8C2A /* TEXTURE_BUFFER */) t.tex_buffer[t.active_unit] = texture;
}

void on_tex_buffer(GLuint buffer) {
    if (t.active_unit >= 0 && t.active_unit < kUnits && t.tex_buffer[t.active_unit])
        world_ui::on_tex_buffer(t.tex_buffer[t.active_unit], buffer);
}

void on_active_texture(GLenum unit) {
    const int index = static_cast<int>(unit) - static_cast<int>(gl::TEXTURE0);
    t.active_unit = index >= 0 && index < kUnits ? index : 0;
}

void on_bind_textures(GLuint first, GLsizei count, const GLuint* textures) {
    for (GLsizei i = 0; i < count; ++i) {
        const GLuint unit = first + static_cast<GLuint>(i);
        if (unit >= kUnits) break;
        const GLuint texture = textures ? textures[i] : 0;
        const GLenum target = texture && on_render_thread() ? texture_target(texture) : gl::TEXTURE_2D;
        if (!texture) {
            t.tex2d[unit] = t.tex2d_array[unit] = 0;
        } else if (target == gl::TEXTURE_2D) {
            t.tex2d[unit] = texture;
        } else if (target == gl::TEXTURE_2D_ARRAY) {
            t.tex2d_array[unit] = texture;
        }
    }
}

void on_bind_texture_unit(GLuint unit, GLuint texture) { on_bind_textures(unit, 1, &texture); }

void on_bind_image_texture(GLuint unit, GLuint texture, GLint level, GLboolean layered, GLint layer, GLenum access,
                           GLenum format) {
    if (unit >= kImageUnits) return;
    t.images[unit] = {texture, level, layered, layer, access, format};
}

void on_bind_framebuffer(GLenum target, GLuint framebuffer) {
    // Hytale may read back our buffer's name as the current binding and bind it again.
    // (Kept even after it's turned off, so that name never means anything else.)
    const bool ours = framebuffer != 0 && framebuffer == g_vfb.fbo();
    if (ours) framebuffer = 0;
    if (target == gl::FRAMEBUFFER || target == gl::DRAW_FRAMEBUFFER) {
        t.draw_fb = framebuffer;
        t.held_fb = false;
    }
    if (target == gl::FRAMEBUFFER || target == gl::READ_FRAMEBUFFER) t.read_fb = framebuffer;
    if (framebuffer == 0 && on_render_thread() && (g_vfb_on || ours)) glr.glBindFramebuffer(target, real_fb(0));
}

GLenum map_color_buffer(bool draw, GLenum mode) {
    if (!g_vfb_on || !on_render_thread() || (draw ? t.draw_fb : t.read_fb) != 0) return mode;
    switch (mode) {
        case 0x0400: case 0x0401: case 0x0402: case 0x0403: case 0x0404: case 0x0405: case 0x0406: case 0x0407:
        case 0x0408:  // FRONT_LEFT .. FRONT_AND_BACK
            return gl::COLOR_ATTACHMENT0;
        default:
            return mode;
    }
}

bool set_virtual_backbuffer(int width, int height) {
    g_render_thread = GetCurrentThreadId();
    const bool on = width > 0 && height > 0;
    if (on && !g_vfb.resize(width, height)) {
        problem("couldn't make the high-resolution window buffer");
        return set_virtual_backbuffer(0, 0);
    }
    if (on != g_vfb_on) logf(on ? "Window buffer %dx%d for the headset" : "Window buffer back to the window%s", width, height);
    g_vfb_on = on;
    // Hytale's current binding of "the window" moves with it.
    if (t.draw_fb == 0) glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, real_fb(0));
    if (t.read_fb == 0) glr.glBindFramebuffer(gl::READ_FRAMEBUFFER, real_fb(0));
    // Shrink rather than delete, so the framebuffer's name stays ours.
    if (!on && g_vfb.fbo()) g_vfb.resize(16, 16);
    return on;
}

void rebind_window() {
    if (!on_render_thread()) return;
    if (t.draw_fb == 0) glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, real_fb(0));
    if (t.read_fb == 0) glr.glBindFramebuffer(gl::READ_FRAMEBUFFER, real_fb(0));
}

GLuint virtual_backbuffer() { return g_vfb_on ? g_vfb.fbo() : 0; }

void present_virtual_backbuffer(int window_w, int window_h) {
    if (!g_vfb_on || window_w <= 0 || window_h <= 0) return;
    const bool scissor = cap_enabled(gl::SCISSOR_TEST);
    glr.glDisable(gl::SCISSOR_TEST);
    glr.glBindFramebuffer(gl::READ_FRAMEBUFFER, g_vfb.fbo());
    glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, 0);
    glr.glBlitFramebuffer(0, 0, g_vfb.width(), g_vfb.height(), 0, 0, window_w, window_h, gl::COLOR_BUFFER_BIT, gl::LINEAR);
    glr.glBindFramebuffer(gl::READ_FRAMEBUFFER, real_fb(t.read_fb));
    glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, real_fb(t.draw_fb));
    if (scissor) glr.glEnable(gl::SCISSOR_TEST);
}

int render_width() { return g_main_w; }

namespace {
int g_window_viewport_w = 0;
}

void on_layout_change() { ++g_layout_epoch; }

void on_texture_change(GLuint texture) {
    if (!texture) return;
    world_ui::on_texture_change(texture);
    std::lock_guard lock(g_watched_mutex);
    if (g_watched_textures.count(texture)) ++g_layout_epoch;
}

namespace {

std::mutex g_deleted_mutex;
std::vector<GLuint> g_deleted_elsewhere;  // textures deleted by other threads

// OpenGL gives a deleted texture's name to the next new one. Without this, an
// icon could inherit the right eye's copy of one of Hytale's old 3D targets,
// and be taken for the world.
void forget_texture(GLuint texture) {
    if (!texture || texture >= g_textures.size()) return;
    TextureInfo& info = g_textures[texture];
    if (info.twin) {
        settle_fb();
        // Framebuffers keep a deleted texture alive, so their copies go too.
        for (auto& [fb, fbo] : g_fbos) {
            bool uses = false;
            for (const Attachment& a : fbo.attachments)
                if (a.type == static_cast<GLint>(gl::TEXTURE) && a.name == texture) uses = true;
            if (!uses) continue;
            if (fbo.twin && g_item_target.fbo[1] == fbo.twin) g_item_target.frame = -1;
            destroy_twin_fbo(fbo);
            fbo.stereo = false;
            fbo.frame_checked = fbo.epoch_checked = -1;
        }
        glr.glDeleteTextures(1, &info.twin);
    }
    info = TextureInfo{};
    std::lock_guard lock(g_watched_mutex);
    g_watched_textures.erase(texture);
}

void forget_deleted_textures() {
    std::vector<GLuint> names;
    {
        std::lock_guard lock(g_deleted_mutex);
        names.swap(g_deleted_elsewhere);
    }
    for (GLuint texture : names) forget_texture(texture);
}

}  // namespace

void on_delete_textures(GLsizei count, const GLuint* textures) {
    if (count <= 0 || !textures) return;
    ++g_texture_deletions;
    for (GLsizei i = 0; i < count; ++i) on_texture_change(textures[i]);
    if (!on_render_thread()) {
        std::lock_guard lock(g_deleted_mutex);
        g_deleted_elsewhere.insert(g_deleted_elsewhere.end(), textures, textures + count);
        return;
    }
    for (GLsizei i = 0; i < count; ++i) {
        const GLuint texture = textures[i];
        if (!texture) continue;
        forget_texture(texture);
        // Deleting unbinds it.
        for (int unit = 0; unit < kUnits; ++unit) {
            if (t.tex2d[unit] == texture) t.tex2d[unit] = 0;
            if (t.tex2d_array[unit] == texture) t.tex2d_array[unit] = 0;
        }
        for (ImageBinding& image : t.images)
            if (image.texture == texture) image = ImageBinding{};
    }
}

void on_bound_texture_change(GLenum target) {
    if (t.active_unit < 0 || t.active_unit >= kUnits) return;
    if (target == gl::TEXTURE_2D) on_texture_change(t.tex2d[t.active_unit]);
    else if (target == gl::TEXTURE_2D_ARRAY) on_texture_change(t.tex2d_array[t.active_unit]);
}

void on_attach(GLuint framebuffer, GLenum point, GLuint texture) {
    if (!on_render_thread()) return;  // framebuffers aren't shared between threads
    auto it = g_fbos.find(framebuffer);
    if (it == g_fbos.end()) return;
    // Another mip level of a texture that was no use to us still isn't
    // (Hytale's occlusion pyramid attaches each of its levels in turn).
    if (!it->second.stereo && texture)
        for (const Attachment& a : it->second.seen)
            if (a.point == point && a.name == texture && a.type == static_cast<GLint>(gl::TEXTURE)) return;
    it->second.epoch_checked = -1;
}

void on_attach_bound(GLenum target, GLenum point, GLuint texture) {
    on_attach(target == gl::READ_FRAMEBUFFER ? t.read_fb : t.draw_fb, point, texture);
}

void on_enable(GLenum cap, bool on) {
    if (bool* tracked = tracked_cap(cap)) *tracked = on;
}

void on_blend_func(GLenum src_rgb, GLenum dst_rgb, GLenum src_alpha, GLenum dst_alpha) {
    g_caps.blend_func[0] = src_rgb;
    g_caps.blend_func[1] = dst_rgb;
    g_caps.blend_func[2] = src_alpha;
    g_caps.blend_func[3] = dst_alpha;
}

void on_viewport(GLsizei width) {
    if (on_render_thread() && t.draw_fb == 0) g_window_viewport_w = width;
}

int window_viewport_width() { return g_window_viewport_w; }

void on_use_program(GLuint program) { t.program = program; }

void on_link(GLuint program) {
    GLuint shaders[8] = {};
    GLsizei count = 0;
    // Programs can link before our GL functions are loaded; never call through a null one.
    if ((glr.ready || gl_api_init()) && glr.glGetAttachedShaders)
        glr.glGetAttachedShaders(program, 8, &count, shaders);
    std::lock_guard lock(g_relink_mutex);
    g_relinked.push_back(program);
    g_fp_programs.erase(program);
    for (GLsizei i = 0; i < count; ++i)
        if (g_fp_shaders.count(shaders[i])) g_fp_programs.insert(program);
}

void on_model_matrix(GLuint program, GLint location, const GLfloat* value) {
    if (!value || location < 0 || !on_render_thread()) return;
    const ProgramInfo& info = program_info(program);
    if (info.first_person && location == info.model_matrix) std::memcpy(g_fp_model, value, sizeof(g_fp_model));
}

void on_shader_source(GLuint shader, const std::string& source) {
    std::lock_guard lock(g_relink_mutex);
    if (source.find("#define FIRST_PERSON_VIEW 1") != std::string::npos)
        g_fp_shaders.insert(shader);
    else
        g_fp_shaders.erase(shader);
}


void on_uniform_block_binding(GLuint program, GLuint index, GLuint binding) {
    if (!on_render_thread()) return;
    auto it = g_programs.find(program);
    if (it != g_programs.end() && it->second.scene_block == static_cast<GLint>(index))
        it->second.scene_binding = static_cast<GLint>(binding);
}

void on_bind_vertex_array(GLuint array) { t.vao = static_cast<GLint>(array); }

void on_bind_buffer(GLenum target, GLuint buffer) {
    const int slot = buffer_slot(target);
    if (slot >= 0) t.buffers[slot] = buffer;
}

void on_bind_buffer_range(GLenum target, GLuint index, GLuint buffer, GLintptr offset, GLsizeiptr size) {
    on_bind_buffer(target, buffer);
    if (target == gl::UNIFORM_BUFFER && index < kUboIndices) {
        t.ubo[index] = {buffer, offset, size};
        if (t.held_ubo == static_cast<int>(index)) t.held_ubo = -1;
    }
}

GLuint current_program() { return t.program; }

GLuint buffer_bound(GLenum target) {
    const int slot = buffer_slot(target);
    return slot >= 0 ? t.buffers[slot] : 0;
}

void on_buffer_data(GLuint buffer, GLsizeiptr size, const void* data) {
    world_ui::on_buffer_data(buffer, size, data);
    std::lock_guard lock(g_shadow_mutex);
    auto it = g_shadows.find(buffer);
    if (it == g_shadows.end() || size < 0) return;
    Shadow& shadow = it->second;
    shadow.size = static_cast<size_t>(size);
    shadow.data.clear();
    shadow.written = false;
    shadow.map = nullptr;
    shadow.persistent = false;
    ++shadow.version;
    if (data) store(shadow, 0, shadow.size, data);
}

void on_buffer_sub_data(GLuint buffer, GLintptr offset, GLsizeiptr size, const void* data) {
    world_ui::on_buffer_sub_data(buffer, offset, size, data);
    if (!data || offset < 0 || size <= 0) return;
    std::lock_guard lock(g_shadow_mutex);
    auto it = g_shadows.find(buffer);
    if (it == g_shadows.end()) return;
    store(it->second, static_cast<size_t>(offset), static_cast<size_t>(size), data);
}

void on_map(GLuint buffer, GLintptr offset, GLsizeiptr length, GLbitfield access, void* pointer) {
    world_ui::on_map(buffer, offset, length, pointer);
    std::lock_guard lock(g_shadow_mutex);
    auto it = g_shadows.find(buffer);
    if (it == g_shadows.end() || !pointer) return;
    Shadow& shadow = it->second;
    if (length <= 0) length = static_cast<GLsizeiptr>(shadow.size ? shadow.size : shadow.data.size());  // whole-buffer map
    if (length <= 0) return;
    shadow.map = static_cast<uint8_t*>(pointer);
    shadow.map_offset = offset;
    shadow.map_length = length;
    shadow.persistent = (access & 0x0040 /* MAP_PERSISTENT_BIT */) != 0;
}

void on_flush(GLuint buffer, GLintptr offset, GLsizeiptr length) {
    std::lock_guard lock(g_shadow_mutex);
    auto it = g_shadows.find(buffer);
    if (it == g_shadows.end()) return;
    Shadow& shadow = it->second;
    if (!shadow.map || offset < 0 || length <= 0 || offset + length > shadow.map_length) return;
    store(shadow, static_cast<size_t>(shadow.map_offset + offset), static_cast<size_t>(length), shadow.map + offset);
}

void on_unmap(GLuint buffer) {
    world_ui::on_unmap(buffer);
    std::lock_guard lock(g_shadow_mutex);
    auto it = g_shadows.find(buffer);
    if (it == g_shadows.end()) return;
    Shadow& shadow = it->second;
    if (shadow.map && !shadow.persistent)
        store(shadow, static_cast<size_t>(shadow.map_offset), static_cast<size_t>(shadow.map_length), shadow.map);
    shadow.map = nullptr;
    shadow.persistent = false;
}

namespace {

std::mutex g_deleted_buffers_mutex;
std::vector<GLuint> g_deleted_buffers;  // by another thread; their eye copies are still to be deleted

void forget_eye_copies(GLuint buffer) {
    for (auto it = g_eye_ubos.lower_bound({buffer, 0}); it != g_eye_ubos.end() && it->first.first == buffer;) {
        if (it->second.buffer[0]) glr.glDeleteBuffers(2, it->second.buffer);
        it = g_eye_ubos.erase(it);
    }
}

void forget_deleted_buffers() {
    std::vector<GLuint> names;
    {
        std::lock_guard lock(g_deleted_buffers_mutex);
        names.swap(g_deleted_buffers);
    }
    if (names.empty()) return;
    settle_ubo();
    for (GLuint buffer : names) forget_eye_copies(buffer);
}

}  // namespace

// OpenGL gives a deleted buffer's name to the next one made, which can be
// anything: after leaving a world, one of Hytale's biggest.
void on_delete_buffers(GLsizei count, const GLuint* buffers) {
    if (count <= 0 || !buffers) return;
    world_ui::on_delete_buffers(count, buffers);
    {
        std::lock_guard lock(g_shadow_mutex);
        for (GLsizei i = 0; i < count; ++i) g_shadows.erase(buffers[i]);
    }
    if (!on_render_thread()) {
        std::lock_guard lock(g_deleted_buffers_mutex);
        g_deleted_buffers.insert(g_deleted_buffers.end(), buffers, buffers + count);
        return;
    }
    settle_ubo();
    for (GLsizei i = 0; i < count; ++i) {
        const GLuint buffer = buffers[i];
        if (!buffer) continue;
        forget_eye_copies(buffer);
        // Deleting unbinds it.
        for (GLuint& bound : t.buffers)
            if (bound == buffer) bound = 0;
        for (auto& range : t.ubo)
            if (range.buffer == buffer) range = {};
    }
}

void on_uniform(GLuint program, GLint location, GLsizei count, const GLfloat* value, int floats_each) {
    if (!value || location < 0 || !on_render_thread()) return;
    auto it = g_programs.find(program);
    if (it == g_programs.end()) return;
    for (UniformPatch& patch : it->second.patches) {
        if (patch.floats_each != floats_each || location < patch.location || location >= patch.location + patch.count)
            continue;
        const int first = location - patch.location;
        const int n = count < patch.count - first ? count : patch.count - first;
        std::memcpy(patch.mono + first * floats_each, value, static_cast<size_t>(n * floats_each) * sizeof(float));
        if (first == 0 && n == patch.count) patch.have_mono = true;
        else if (!patch.have_mono) fetch_mono(program, patch);
    }
}

void on_uniform_2i(GLuint program, GLint location, GLint y) {
    if (location < 0 || !on_render_thread() || !program) return;
    if (program_info(program).draw_id == location) world_ui::on_draw_id(g_frame, y);
}

void on_draw_buffers(GLsizei count, const GLenum* buffers) {
    if (!on_render_thread()) return;
    if (t.draw_fb == 0) {
        if (g_vfb_on && count > 0 && buffers) {
            GLenum mapped = map_color_buffer(true, buffers[0]);
            glr.glDrawBuffers(1, &mapped);
        }
        return;
    }
    auto it = g_fbos.find(t.draw_fb);
    if (it == g_fbos.end() || !it->second.twin) return;
    glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, it->second.twin);
    glr.glDrawBuffers(count, buffers);
    glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, real_fb(t.draw_fb));
}

void on_delete_framebuffers(GLsizei count, const GLuint* framebuffers) {
    if (!framebuffers || !on_render_thread()) return;
    for (GLsizei i = 0; i < count; ++i) {
        auto it = g_fbos.find(framebuffers[i]);
        if (it == g_fbos.end()) continue;
        destroy_twin_fbo(it->second);
        g_fbos.erase(it);
    }
}

// --- Draws ---

// How far the farther eye is from Hytale's camera, in world units.
float eye_reach() {
    float reach = 0;
    for (const Eye& eye : g_eye) {
        const Mat4 at = inverse_rigid(eye.view);
        reach = std::fmax(reach, length(Vec3{at.at(0, 3), at.at(1, 3), at.at(2, 3)}));
    }
    return reach;
}

// Whether both eyes are close enough to Hytale's camera for its occlusion
// culling to hold for them.
bool eyes_near_camera() {
    return g_eye_valid && eye_reach() < 1.0f;
}

// Hytale's test of what's hidden, about to run: allows for how far your eyes
// are from its camera. Something hidden behind an edge d away from the camera
// can show past it by up to reach / d.
GLint g_cull_location = -1;
void relax_culling() {
    if (!t.program || !g_eye_valid || !g_mono.valid) return;
    const GLint location = program_info(t.program).cull;
    if (location < 0) return;
    constexpr float kPast = 0.05f;  // how far past an edge we allow for, as a tangent
    // The eyes are last frame's: add how far they may have moved since.
    const float nearest = (eye_reach() + 0.03f) / kPast;
    const Mat4& p = g_mono.projection;
    const float depth = (p.at(2, 3) / nearest - p.at(2, 2)) * 0.5f + 0.5f;
    // Its depth map only covers what its camera faces. Where your view goes past
    // that, it says nothing about what's hidden: nothing is.
    const Mat4 projections[2] = {g_eye[0].projection, g_eye[1].projection}, views[2] = {g_eye[0].view, g_eye[1].view};
    const bool past = g_drawn_at_gaze && view_past_edge(p, g_mono.view, projections, views) > -0.1f;
    glr.glUniform3f(location, kPast * p.at(0, 0) * 0.5f, kPast * p.at(1, 1) * 0.5f, past ? 1e9f : depth);
    g_cull_location = location;
}

void restore_reprojection();
void restore_culling() {
    restore_reprojection();
    if (g_cull_location < 0) return;
    glr.glUniform3f(g_cull_location, 0, 0, 0);
    g_cull_location = -1;
}

// Hytale cuts off what's closer than its near distance, which leaves holes in a
// block right at your face. Clamping depth instead draws it. Held from the first
// draw of the world until the frame ends or Hytale draws something else.
void hold_depth_clamp() {
    if (g_depth_clamp) return;
    if (cap_enabled(kDepthClamp)) return;
    glr.glEnable(kDepthClamp);
    g_depth_clamp = true;
}

// Hytale marks far terrain (16 blocks and on) as hidden behind what it drew last
// frame: it moves that frame's depth to where its camera is now, a point per
// texel. What it drew last is the left eye's picture, so the depth has to be
// moved from there. False when it can't be.
ProgramInfo* g_reprojecting = nullptr;
bool reproject_from_left_eye() {
    const Previous& left = g_previous[0];
    if (g_setup.no_occlusion || !left.valid || !eyes_near_camera()) return false;
    ProgramInfo& info = program_info(t.program);
    const UniformPatch *projection = nullptr, *reproject = nullptr;
    for (UniformPatch& patch : info.patches) {
        if (!patch.have_mono) fetch_mono(t.program, patch);
        if (patch.kind == PatchKind::Projection) projection = &patch;
        if (patch.kind == PatchKind::Reproject) reproject = &patch;
    }
    if (!projection || !reproject) return false;
    const Mat4 from_eye = reproject_from_eye(mat_at(reproject->mono), left.mono_view, left.view);
    glr.glUniformMatrix4fv(projection->location, 1, gl::FALSE_, left.projection.m);
    glr.glUniformMatrix4fv(reproject->location, 1, gl::FALSE_, from_eye.m);
    g_reprojecting = &info;
    return true;
}

void restore_reprojection() {
    if (g_reprojecting) restore_patches(*g_reprojecting);
    g_reprojecting = nullptr;
}

bool skip_draw(GLenum mode) {
    if ((mode != gl::TRIANGLES && mode != gl::POINTS) || !active() || t.draw_fb == 0 || !t.program)
        return false;
    FboInfo& info = g_fbos[t.draw_fb];
    classify(gl::DRAW_FRAMEBUFFER, t.draw_fb);
    if (!info.occluder) return false;
    static bool logged[2] = {};
    if (mode == gl::POINTS) {
        if (cap_enabled(0x8C89 /* RASTERIZER_DISCARD */)) return false;
        const bool moved = reproject_from_left_eye();
        if (moved && !logged[1]) {
            logged[1] = true;
            logf("Stereo: hiding far terrain by what the left eye saw last frame");
        }
        return !moved;
    }
    // Occluders hide what's behind them from where Hytale's camera is. That's
    // right for your eyes too unless you've leaned well away from it. Without
    // them everything in view is drawn, which can be several times the draws.
    if (!g_setup.no_occlusion && eyes_near_camera()) return false;
    // Occluders are drawn with the camera block; the depth pyramid built from
    // them afterwards isn't, and runs on the cleared depth.
    if (program_info(t.program).scene_binding < 0) return false;
    if (!logged[0]) {
        logged[0] = true;
        logf("Stereo: skipping Hytale's occluders");
    }
    return true;
}

// Hytale draws first person as several models (arm, sleeves, gloves, the held
// item...) that share one model matrix; each has its own bones. For working on
// telling them apart, a frame every few seconds logs them, but only when the
// HYTALEVR_LOG_FIRST_PERSON environment variable is set: reading the bones back
// makes the driver wait for the GPU, which showed as a hitch every 5 seconds.
bool log_first_person_draws() {
    static const bool on = GetEnvironmentVariableA("HYTALEVR_LOG_FIRST_PERSON", nullptr, 0) > 0;
    return on;
}

void note_first_person_draw(GLsizei count) {
    if (!log_first_person_draws()) return;
    static int log_frame = -1, logged = 0;
    static DWORD next = 0;
    const ProgramInfo& info = program_info(t.program);
    if (!info.first_person) return;
    if (log_frame != g_frame) {
        const DWORD now = GetTickCount();
        if (now < next) return;
        next = now + 5000;
        log_frame = g_frame;
        logged = 0;
    }
    if (logged >= 24) return;
    ++logged;
    GLint binding = -1, vao = 0;
    if (info.node_block >= 0)
        glr.glGetActiveUniformBlockiv(t.program, static_cast<GLuint>(info.node_block), gl::UNIFORM_BLOCK_BINDING,
                                      &binding);
    glr.glGetIntegerv(gl::VERTEX_ARRAY_BINDING, &vao);
    UboBinding nodes;
    if (binding >= 0 && binding < kUboIndices) nodes = t.ubo[binding];
    static float bones[16 * 32];
    std::memset(bones, 0, sizeof(bones));
    const GLsizeiptr bytes = nodes.size > 0 && nodes.size < static_cast<GLsizeiptr>(sizeof(bones)) ? nodes.size : 64;
    if (nodes.buffer && glr.has_dsa) glr.glGetNamedBufferSubData(nodes.buffer, nodes.offset, bytes, bones);
    const float* root = bones;
    const float* last = bones + 16 * (bytes / 64 - 1);
    const float* m = g_fp_model;
    logf("First person draw %d (frame %d, program %u): %d indices, %lld bytes of bones, vao %d, textures %u %u %u, "
         "root bone at (%.1f %.1f %.1f), last bone at (%.1f %.1f %.1f), model x (%.4f %.4f %.4f) y (%.4f %.4f %.4f) z (%.4f %.4f %.4f) at "
         "(%.3f %.3f %.3f)",
         logged, g_frame, t.program, count, static_cast<long long>(nodes.size), vao, t.tex2d[0], t.tex2d[1], t.tex2d[2],
         root[12], root[13], root[14], last[12], last[13], last[14], m[0], m[1], m[2], m[4], m[5], m[6], m[8], m[9], m[10], m[12], m[13], m[14]);
}

bool draw_begin(GLenum mode, GLsizei count) {
    g_draw_indices = count;
    g_pending = Pending{};
    if (!active()) return false;
    if (t.program) {
        note_first_person_draw(count);
        if (!g_tiles_drawn && program_info(t.program).map_tiles) {
            g_tiles_drawn = true;
            for (UniformPatch& patch : program_info(t.program).patches) {
                if (patch.kind != PatchKind::ViewProjection) continue;
                if (!patch.have_mono) fetch_mono(t.program, patch);
                g_map_view = mat_at(patch.mono);
            }
        }
    }
    // Simulation passes (transform feedback with rasterizing off) must run once.
    if (mode == gl::POINTS && cap_enabled(0x8C89 /* RASTERIZER_DISCARD */)) {
        relax_culling();
        return false;
    }
    Pending& p = g_pending;
    if (t.draw_fb != 0) {
        if (!classify(gl::DRAW_FRAMEBUFFER, t.draw_fb)) {
            g_shadow_draw = g_fbos[t.draw_fb].shadow;
            release_depth_clamp();
            return false;
        }
        p.kind = Kind::Target;
    } else {
        const bool fullscreen = (mode == gl::TRIANGLES || mode == gl::TRIANGLE_STRIP) && count > 0 && count <= 6;
        // Only a frame with the world in it has a final picture: a loading screen's
        // own images aren't one, whatever textures they use. Nor is a screen like
        // the map or the chapters: Hytale draws those into a texture as big as the
        // picture first, and that belongs on the panel.
        const bool picture = g_world_drawn && fullscreen && (!g_composited || !g_hud_since_composite) &&
                             samples_stereo_texture();
        const bool page = picture && t.program && program_info(t.program).draws_pages;
        if (page && shows_page(program_info(t.program))) {
            static bool logged[2] = {};
            if (!logged[g_composited])
                logf(g_composited ? "Stereo: one of Hytale's full screens goes on the panel"
                                  : "Stereo: one of Hytale's full screens came without the world behind it");
            logged[g_composited] = true;
            g_page_drawn = true;
        }
        if (picture && !page) {
            p.kind = Kind::Composite;
        } else if (g_composited) {
            p.kind = Kind::Hud;
        } else {
            return false;
        }
    }
    if (p.kind != Kind::Target) settle();
    p.first = t.held_fb ? 1 : 0;
    if (t.program) {
        ProgramInfo& info = program_info(t.program);
        p.program = &info;
        if (info.world_text && p.kind == Kind::Hud && g_eye_frame == g_frame) {
            for (UniformPatch& patch : info.patches) {
                if (patch.kind != PatchKind::ViewProjection) continue;
                if (!patch.have_mono) fetch_mono(t.program, patch);
                if (is_perspective(mat_at(patch.mono))) p.kind = Kind::WorldText;
            }
        }
        if (info.bodies_unit >= 0 && info.bodies_unit < kUnits && p.kind == Kind::Target)
            world_ui::on_bodies(g_frame, t.tex_buffer[info.bodies_unit]);
        if (p.kind == Kind::WorldText) {
            // Hytale's own draw stays as it is.
        } else if (p.kind != Kind::Hud && info.scene_binding >= 0 && info.scene_binding < kUboIndices &&
            info.scene_size >= sd::kBlockSize && t.ubo[info.scene_binding].buffer) {
            const UboBinding& b = t.ubo[info.scene_binding];
            p.eye_ubo = refresh_scene(b.buffer, b.offset, info.scene_size);
            if (g_failed_frame) {
                g_pending = Pending{};
                return false;
            }
            if (p.eye_ubo) sync_fp_particle_view(*p.eye_ubo), sync_other_hand(info);
            if (p.eye_ubo) {
                p.ubo_index = info.scene_binding;
                bind_eye_ubo(p, p.first);
                if (p.kind == Kind::Target) {
                    g_world_drawn = true;
                    hold_depth_clamp();
                    note_world_depth();
                }
            }
        }
        if (p.ubo_index < 0) settle_ubo();
        if (info.images && p.kind == Kind::Target) sync_images();
        if (!g_eye_valid) {
            // No camera block seen yet this session: nothing to place the eyes with.
            g_pending = Pending{};
            return false;
        }
        if (p.kind != Kind::Hud && p.kind != Kind::WorldText && !info.patches.empty()) set_patches(info, p.first);
    }
    if (p.first == 1) remap_textures(p);
    if (p.kind == Kind::Composite) begin_composite();
    ++g_stereo_draws;
    ++g_stats.doubled;
    return true;
}

// --- Hytale's held item in the hand ---
//
// First person is several models drawn one after another: the arm's pieces
// share one uModelMatrix (a 1/64 scale turned to face the camera), and the
// held item gets its own. The arm's pieces are hidden, since the hands are
// ours, and the item sits steady in your grip, upright out of your fist.

GLint g_fp_moved_location = -1;

bool arm_shaped(const Mat4& m, float size) {
    const float slack = size * 0.1f;
    return std::fabs(m.at(0, 0) + size) < slack && std::fabs(m.at(1, 1) - size) < slack &&
           std::fabs(m.at(2, 2) + size) < slack;
}

// The arm's pieces all share one matrix each frame, and come before the
// item. An item held square to the view looks arm-shaped too; it's told
// apart by having a matrix of its own, so it isn't hidden with the arm.
int g_arm_frame = -1000;
float g_arm_matrix[16] = {};

bool is_arm_piece(const Mat4& model, float size) {
    if (size <= 0 || !arm_shaped(model, size)) return false;
    if (g_arm_frame != g_frame) {
        g_arm_frame = g_frame;
        std::memcpy(g_arm_matrix, model.m, sizeof(g_arm_matrix));
        return true;
    }
    return std::memcmp(g_arm_matrix, model.m, sizeof(g_arm_matrix)) == 0;
}

// A held item's shape, from its mesh: which way it's long, which way its
// head or blade sticks out, and where to hold it. Read once it has settled in
// the hand (not mid equip animation), so Hytale's animations don't shake it.
struct ItemShape {
    bool known = false;
    bool slender = false;  // much longer than it is wide, like meat on a bone
    bool settled = false;  // read again after its first frames, once the equip animation is over
    int first_frame = 0;
    int id = 0;            // tells item models apart across runs, for the menu's fixes
    float tip = 0;         // item units from the grip to the far end
    float tail = 0;        // and to the handle's end
    Mat4 hold;  // item units in, grip frame out: length along +Z, head toward +X, grip point at 0
};
// By vertex array, where its indices start, how many, and the hand it's in; forgotten when
// what's held changes kind. Items share index counts (144 is common), and
// can share one vertex array, so the start tells them apart.
std::map<std::tuple<GLint, uintptr_t, GLsizei, int>, ItemShape> g_item_shapes;
EyeSetup::Held g_item_shapes_held = EyeSetup::Held::Other;
float g_held_reach = 0;  // world units from the grip to the held item's far end
float g_held_tail = 0;   // and to its handle's end
int g_held_reach_frame = -1000;

float half_to_float(uint16_t h) {
    const uint32_t sign = (h & 0x8000u) << 16, exponent = (h >> 10) & 0x1Fu, mantissa = h & 0x3FFu;
    uint32_t bits;
    if (exponent == 0) {
        if (mantissa == 0) {
            bits = sign;
        } else {  // subnormal
            int e = -1;
            uint32_t m = mantissa;
            do { ++e, m <<= 1; } while (!(m & 0x400u));
            bits = sign | static_cast<uint32_t>(127 - 15 - e) << 23 | (m & 0x3FFu) << 13;
        }
    } else if (exponent == 31) {
        bits = sign | 0x7F800000u | mantissa << 13;
    } else {
        bits = sign | (exponent + 127 - 15) << 23 | mantissa << 13;
    }
    float f;
    std::memcpy(&f, &bits, sizeof(f));
    return f;
}

// One vertex attribute of the bound vertex array, read back for vertices
// [first, last]. Empty when it isn't in a buffer or can't be read.
struct AttribData {
    std::vector<uint8_t> bytes;
    GLint size = 0, stride = 0;
    GLenum type = 0;
    bool normalized = false;
    const uint8_t* at(uint32_t vertex, uint32_t first) const { return bytes.data() + static_cast<size_t>(vertex - first) * static_cast<size_t>(stride); }
};

bool read_attrib(GLuint program, const char* name, uint32_t first, uint32_t last, AttribData& out) {
    const GLint location = glr.glGetAttribLocation(program, name);
    if (location < 0) return false;
    const GLuint index = static_cast<GLuint>(location);
    GLint enabled = 0, buffer = 0, size = 0, stride = 0, type = 0, normalized = 0;
    glr.glGetVertexAttribiv(index, gl::VERTEX_ATTRIB_ARRAY_ENABLED, &enabled);
    glr.glGetVertexAttribiv(index, gl::VERTEX_ATTRIB_ARRAY_BUFFER_BINDING, &buffer);
    glr.glGetVertexAttribiv(index, gl::VERTEX_ATTRIB_ARRAY_SIZE, &size);
    glr.glGetVertexAttribiv(index, gl::VERTEX_ATTRIB_ARRAY_STRIDE, &stride);
    glr.glGetVertexAttribiv(index, gl::VERTEX_ATTRIB_ARRAY_TYPE, &type);
    glr.glGetVertexAttribiv(index, gl::VERTEX_ATTRIB_ARRAY_NORMALIZED, &normalized);
    void* pointer = nullptr;
    glr.glGetVertexAttribPointerv(index, gl::VERTEX_ATTRIB_ARRAY_POINTER, &pointer);
    if (!enabled || buffer <= 0 || size < 1 || size > 4) return false;
    const GLenum kind = static_cast<GLenum>(type);
    const int component = kind == gl::FLOAT || kind == gl::UNSIGNED_INT || kind == gl::INT_         ? 4
                          : kind == gl::HALF_FLOAT || kind == gl::SHORT_ || kind == gl::UNSIGNED_SHORT ? 2
                          : kind == gl::BYTE_ || kind == gl::UNSIGNED_BYTE                        ? 1
                                                                                                  : 0;
    if (!component) return false;
    const GLint element = component * size;
    if (stride == 0) stride = element;
    const size_t span = static_cast<size_t>(last - first) * static_cast<size_t>(stride) + static_cast<size_t>(element);
    if (span > (8u << 20)) return false;  // far bigger than any held item
    out.bytes.assign(span, 0);
    out.size = size, out.stride = stride, out.type = kind, out.normalized = normalized != 0;
    const GLintptr offset = static_cast<GLintptr>(reinterpret_cast<uintptr_t>(pointer)) +
                            static_cast<GLintptr>(first) * static_cast<GLintptr>(stride);
    glr.glGetNamedBufferSubData(static_cast<GLuint>(buffer), offset, static_cast<GLsizeiptr>(span), out.bytes.data());
    return true;
}

float attrib_component(const AttribData& a, const uint8_t* p, int i) {
    switch (a.type) {
        case gl::FLOAT: { float f; std::memcpy(&f, p + 4 * i, 4); return f; }
        case gl::HALF_FLOAT: { uint16_t h; std::memcpy(&h, p + 2 * i, 2); return half_to_float(h); }
        case gl::SHORT_: { int16_t v; std::memcpy(&v, p + 2 * i, 2); return a.normalized ? std::max(v / 32767.0f, -1.0f) : v; }
        case gl::UNSIGNED_SHORT: { uint16_t v; std::memcpy(&v, p + 2 * i, 2); return a.normalized ? v / 65535.0f : v; }
        case gl::INT_: { int32_t v; std::memcpy(&v, p + 4 * i, 4); return static_cast<float>(v); }
        case gl::UNSIGNED_INT: { uint32_t v; std::memcpy(&v, p + 4 * i, 4); return static_cast<float>(v); }
        case gl::BYTE_: return a.normalized ? std::max(static_cast<int8_t>(p[i]) / 127.0f, -1.0f) : static_cast<int8_t>(p[i]);
        default: return a.normalized ? p[i] / 255.0f : p[i];
    }
}

// The held item's mesh as Hytale's vertex shader places it in the item's own
// units: each vertex the draw uses, moved by its part (bone), whose index
// sits in vertPackedData. Empty when it can't be read back.
std::vector<Vec3> read_item_mesh(GLsizei count, const DrawElements& elements, const float* nodes, int node_count) {
    std::vector<Vec3> points;
    if (!elements.indexed || count <= 0 || count > 200000 || !glr.glGetAttribLocation || !glr.glGetVertexAttribiv ||
        !glr.glGetVertexAttribPointerv)
        return points;
    const int index_size = elements.type == gl::UNSIGNED_INT ? 4 : elements.type == gl::UNSIGNED_SHORT ? 2
                           : elements.type == gl::UNSIGNED_BYTE ? 1 : 0;
    GLint element_buffer = 0;
    glr.glGetIntegerv(gl::ELEMENT_ARRAY_BUFFER_BINDING, &element_buffer);
    if (!index_size || element_buffer <= 0) return points;
    std::vector<uint8_t> raw(static_cast<size_t>(count) * static_cast<size_t>(index_size));
    glr.glGetNamedBufferSubData(static_cast<GLuint>(element_buffer),
                                static_cast<GLintptr>(reinterpret_cast<uintptr_t>(elements.indices)),
                                static_cast<GLsizeiptr>(raw.size()), raw.data());
    std::vector<uint32_t> indices(static_cast<size_t>(count));
    uint32_t first = UINT32_MAX, last = 0;
    for (GLsizei i = 0; i < count; ++i) {
        uint32_t v = 0;
        if (index_size == 4) std::memcpy(&v, raw.data() + 4 * i, 4);
        else if (index_size == 2) { uint16_t s16; std::memcpy(&s16, raw.data() + 2 * i, 2); v = s16; }
        else v = raw[static_cast<size_t>(i)];
        const long long shifted = static_cast<long long>(v) + elements.base_vertex;
        if (shifted < 0 || shifted > 0x7FFFFFFF) return points;
        v = static_cast<uint32_t>(shifted);
        indices[static_cast<size_t>(i)] = v;
        first = std::min(first, v), last = std::max(last, v);
    }
    if (first > last || last - first > 500000) return points;
    AttribData position, packed;
    if (!read_attrib(t.program, "vertPosition", first, last, position) || position.size < 3 ||
        !read_attrib(t.program, "vertPackedData", first, last, packed) ||
        (packed.type != gl::UNSIGNED_INT && packed.type != gl::INT_))
        return points;
    std::vector<uint8_t> seen(last - first + 1, 0);
    for (uint32_t v : indices) {
        if (seen[v - first]) continue;
        seen[v - first] = 1;
        uint32_t data;
        std::memcpy(&data, packed.at(v, first), 4);
        const int node = static_cast<int>((data >> 5) & 0xFFFFu);
        if (node >= node_count) continue;
        const float* m = nodes + 16 * node;
        // A part scaled to nothing is hidden.
        if (m[0] == 0 && m[1] == 0 && m[2] == 0 && m[4] == 0 && m[5] == 0 && m[6] == 0) continue;
        const uint8_t* p = position.at(v, first);
        const float x = attrib_component(position, p, 0), y = attrib_component(position, p, 1),
                    z = attrib_component(position, p, 2);
        // As the shader does: [0][3] and [1][3] carry a texture offset, not position.
        const Vec3 at{m[0] * x + m[4] * y + m[8] * z + m[12], m[1] * x + m[5] * y + m[9] * z + m[13],
                      m[2] * x + m[6] * y + m[10] * z + m[14]};
        if (std::isfinite(at.x) && std::isfinite(at.y) && std::isfinite(at.z)) points.push_back(at);
    }
    return points;
}

ItemShape learn_item_shape(GLsizei count, const DrawElements& elements, int side) {
    ItemShape shape;
    shape.first_frame = g_frame;
    const ProgramInfo& info = program_info(t.program);
    GLint binding = -1;
    if (info.node_block >= 0)
        glr.glGetActiveUniformBlockiv(t.program, static_cast<GLuint>(info.node_block), gl::UNIFORM_BLOCK_BINDING,
                                      &binding);
    if (binding < 0 || binding >= kUboIndices || !glr.has_dsa) return shape;
    const UboBinding& nodes = t.ubo[binding];
    static float raw[16 * 256];
    const GLsizeiptr bytes = std::min<GLsizeiptr>(nodes.size > 0 ? nodes.size : 1024, sizeof(raw)) / 64 * 64;
    if (!nodes.buffer || bytes <= 0) return shape;
    glr.glGetNamedBufferSubData(nodes.buffer, nodes.offset, bytes, raw);
    const int node_count = static_cast<int>(bytes / 64);
    // The parts' pivots, a rough stand-in for the mesh when it can't be read.
    std::vector<Vec3> parts;
    for (int n = 0; n < node_count; ++n) {
        const float* m = raw + 16 * n;
        if (m[0] == 0 && m[5] == 0 && m[10] == 0) continue;  // unused slot
        const Vec3 p{m[12], m[13], m[14]};
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) continue;
        parts.push_back(p);
    }
    std::vector<Vec3> mesh = read_item_mesh(count, elements, raw, node_count);
    const bool from_mesh = mesh.size() >= 4;
    const std::vector<Vec3>& points = from_mesh ? mesh : parts;
    using Held = EyeSetup::Held;
    // What the plugin says is held is in your item hand; the other may have a shield.
    const Held held = side == g_setup.item_hand ? g_setup.held : g_setup.offhand_shield ? Held::Shield : Held::Other;
    const ItemFacing facing = held == Held::Bow        ? ItemFacing::Bow
                              : held == Held::Crossbow ? ItemFacing::Crossbow
                              : held == Held::Aimed    ? ItemFacing::Gun
                              : held == Held::Shield   ? (side == 0 ? ItemFacing::ShieldLeft : ItemFacing::ShieldRight)
                                                       : ItemFacing::Guess;
    const ItemMeasure measure = measure_item(points, facing);
    if (!measure.ok) return shape;
    const float length = measure.length;
    // By its size, the same for each of the meshes an item is drawn in.
    shape.id = static_cast<int>(points.size() % 100000) * 1000 + static_cast<int>(std::lround(length)) % 1000;
    if (shape.id == 0) shape.id = 1;
    // Under numbers of their own, so a turn saved in the menu while these
    // were guessed (and came out wrong) isn't applied to them now.
    if (facing != ItemFacing::Guess) shape.id += 100000000;
    Vec3 u = measure.up, v = measure.out;
    // Turned around from the menu, for the odd item the guesses above get wrong.
    const auto fix = g_item_fixes.find(shape.id);
    const int how = fix != g_item_fixes.end() ? fix->second : 0;
    if (how & 1) v = Vec3{} - v;
    if (how & 2) u = Vec3{} - u;
    const Vec3 w = cross(u, v);
    // How far up from the middle the hand goes: by the handle for tools and
    // weapons (where Hytale's own hand holds it, when the item's origin says).
    float along = 0;
    if (held == Held::Other) along = (how & 2) ? -0.35f * length : measure.grip;
    if (held == Held::Aimed || held == Held::Crossbow) along = -0.2f * length;
    // Slender food (meat on a bone, a fish) is held by its end like a handle; round food sits on your hand.
    shape.slender = length >= 1.6f * std::max(measure.width, 0.5f);
    if (held == Held::Food && shape.slender) along = -0.35f * length;
    // On the handle's own line, not the middle of the whole item, which an
    // axe's head pulls to one side.
    const bool by_handle = (held == Held::Other || held == Held::Shield) && from_mesh && !(how & 2);
    const Vec3 grip = (by_handle ? measure.handle_center : measure.center) + u * along;
    shape.tip = length * 0.5f - along;
    shape.tail = length * 0.5f + along;
    // Rows: item vectors onto v (x), u x v (y), u (z).
    Mat4 r;
    r.at(0, 0) = v.x, r.at(0, 1) = v.y, r.at(0, 2) = v.z;
    r.at(1, 0) = w.x, r.at(1, 1) = w.y, r.at(1, 2) = w.z;
    r.at(2, 0) = u.x, r.at(2, 1) = u.y, r.at(2, 2) = u.z;
    shape.hold = r * translation(Vec3{} - grip);
    shape.known = true;
    logf("Hands: item %d (%d indices, %s of %zu points) %.0f units long along %c, handle told by its %s, held %s%s",
         shape.id, count, from_mesh ? "mesh" : "part pivots", points.size(), length, "xyz"[measure.long_axis],
         measure.handle_by_origin ? "origin" : "thinner end",
         held == Held::Other && measure.grip_at_origin && !(how & 2) ? "at its origin"
         : held == Held::Other || (held == Held::Food && shape.slender) ? "near the handle's end"
         : held == Held::Aimed || held == Held::Crossbow                ? "pointing ahead"
                                                                        : "by the middle",
         how ? " (turned around in the menu)" : "");
    return shape;
}

float held_item_reach() { return g_frame - g_held_reach_frame < 30 ? g_held_reach : 0.0f; }
float held_item_tail() { return g_frame - g_held_reach_frame < 30 ? g_held_tail : 0.0f; }

namespace {

// Which of Hytale's hands holds what it's drawing. Its left is at -x, but arms
// cross in some moves (two daggers drawn back for a leap), so an item seen on
// one side for a while stays that hand's. Two daggers are one mesh drawn
// twice, so which of a frame's draws of it this is counts too: told apart only
// by the side they're on, one dagger went missing whenever they were on the same.
bool drawn_by_right_hand(float x, const DrawElements& elements, GLsizei count) {
    struct Seen {
        int score = 0;  // frames on the right, less those on the left
        int frame = -100;
    };
    struct Drawn {
        int times = 0, frame = -100;
    };
    static std::map<std::tuple<GLint, uintptr_t, GLsizei, int>, Seen> seen;
    static std::map<std::tuple<GLint, uintptr_t, GLsizei>, Drawn> drawn;
    if (t.vao < 0) glr.glGetIntegerv(gl::VERTEX_ARRAY_BINDING, &t.vao);
    if (seen.size() > 64) seen.clear(), drawn.clear();
    const uintptr_t mesh = reinterpret_cast<uintptr_t>(elements.indices) + static_cast<uintptr_t>(elements.base_vertex);
    Drawn& before = drawn[{t.vao, mesh, count}];
    if (before.frame != g_frame) before = {0, g_frame};
    Seen& item = seen[{t.vao, mesh, count, before.times++}];
    if (g_frame - item.frame > 10) item.score = 0;
    item.score = std::clamp(item.score + (x >= 0 ? 1 : -1), -300, 300);
    item.frame = g_frame;
    return std::abs(item.score) >= 30 ? item.score > 0 : x >= 0;
}

}  // namespace

bool move_first_person(GLsizei count, const DrawElements& elements) {
    g_fp_moved_location = -1;
    if (!g_setup.hytale_hand || !t.program || !active()) return false;
    const ProgramInfo& info = program_info(t.program);
    if (!info.first_person || info.model_matrix < 0) return false;
    const Mat4 model = mat_at(g_fp_model);
    const float size = std::sqrt(model.at(0, 0) * model.at(0, 0) + model.at(1, 0) * model.at(1, 0) +
                                 model.at(2, 0) * model.at(2, 0));
    Mat4 moved;
    for (float& v : moved.m) v = 0;  // hidden: every vertex at w = 0, clipped away
    int side = g_setup.item_hand;
    // Hytale's off-hand item (its left, at -x) goes in your other hand when
    // it's holding one in each.
    const bool hytale_right = drawn_by_right_hand(model.at(0, 3), elements, count);
    const bool arm = is_arm_piece(model, size);
    if (g_setup.own_model && g_setup.own_item[g_setup.item_hand]) {
        g_held_model = g_setup.own_model, g_held_model_frame = g_frame, g_held_slender = false;
        g_held_reach = g_setup.own_reach, g_held_tail = g_setup.own_tail, g_held_reach_frame = g_frame;
    }
    if (!arm && size > 0) {
        g_item_sides[hytale_right] = true;
        // Only your off hand's item is out: it stays in that hand.
        const bool off_only = g_setup.own_item[1 - side] && !g_setup.own_item[side];
        if (off_only && !(g_item_sides_last[0] && g_item_sides_last[1])) side = 1 - side;
        if (g_item_sides_last[0] && g_item_sides_last[1]) {
            if (!hytale_right) side = 1 - side;
            if (!g_both_logged) {
                g_both_logged = true;
                logf("Hands: an item in each hand; this one at x %.2f goes in your %s hand", model.at(0, 3),
                     side == 0 ? "left" : "right");
            }
        }
    }
    if (arm) {
        // hidden
    } else if (size > 0 && g_setup.grip_valid[side]) {
        Mat4 grip = g_setup.grip[side];
        for (int r = 0; r < 3; ++r) grip.at(r, 3) *= g_setup.world_scale;
        const float k = size * g_setup.item_size * 0.7f;
        const bool main = side == g_setup.item_hand;
        // Its effects go with it.
        const auto carry_particles = [&](const Mat4& placed) {
            HeldEffects& effects = g_held_effects[main ? 0 : 1];
            const Mat4 view = placed * inverse(model);
            const Vec3 at = transform_point(inverse(view), position_of(grip));
            if (std::memcmp(view.m, effects.view.m, sizeof(view.m)) != 0 ||
                std::memcmp(&at, &effects.at, sizeof(at)) != 0) {
                effects.view = view, effects.at = at;
                ++g_held_effects_serial;
            }
            effects.frame = g_frame;
        };
        if (g_setup.own_item[side]) {
            // We draw this one: Hytale's stays hidden. Hytale's matrix takes
            // the same units the model is made in, its grip not at 0.
            const float ws = g_setup.world_scale;
            if (g_setup.own_placed[side]) carry_particles(scale({ws, ws, ws}) * g_setup.own_place[side]);
            glr.glUniformMatrix4fv(info.model_matrix, 1, gl::FALSE_, moved.m);
            g_fp_moved_location = info.model_matrix;
            return true;
        }
        if (t.vao < 0) glr.glGetIntegerv(gl::VERTEX_ARRAY_BINDING, &t.vao);
        const GLint vao = t.vao;
        if (g_setup.held != g_item_shapes_held || g_item_shapes.size() > 64 || g_item_fixes_changed) {
            g_item_fixes_changed = false;
            g_item_shapes.clear();
            g_item_shapes_held = g_setup.held;
        }
        const auto key = std::make_tuple(vao, reinterpret_cast<uintptr_t>(elements.indices) + static_cast<uintptr_t>(elements.base_vertex), count, side);
        auto it = g_item_shapes.find(key);
        if (it == g_item_shapes.end()) it = g_item_shapes.emplace(key, learn_item_shape(count, elements, side)).first;
        // Read again once the equip animation is over: its first frame can
        // catch the item mid swing into the hand.
        if (!it->second.settled && g_frame - it->second.first_frame >= 20) {
            const int first = it->second.first_frame;
            it->second = learn_item_shape(count, elements, side);
            it->second.first_frame = first;
            it->second.settled = true;
        }
        if (side == g_setup.item_hand && it->second.id) {
            g_held_model = it->second.id, g_held_model_frame = g_frame, g_held_slender = it->second.slender;
            if (it->second.known) {
                g_held_reach = it->second.tip * k, g_held_tail = it->second.tail * k;
                g_held_reach_frame = g_frame;
            }
        }
        moved = grip * scale({k, k, k});
        if (it->second.known) moved = moved * it->second.hold;
        carry_particles(moved);
    }
    glr.glUniformMatrix4fv(info.model_matrix, 1, gl::FALSE_, moved.m);
    g_fp_moved_location = info.model_matrix;
    return true;
}

void restore_first_person() {
    if (g_fp_moved_location >= 0) glr.glUniformMatrix4fv(g_fp_moved_location, 1, gl::FALSE_, g_fp_model);
    g_fp_moved_location = -1;
}

namespace {

// Keeps what's drawn over an eye's finished picture from changing its alpha.
void blend_over_eye(Pending& p) {
    if (!cap_enabled(gl::BLEND)) return;
    if (!p.blend_changed) blend_funcs(p.blend);
    glr.glBlendFuncSeparate(p.blend[0], p.blend[1], 0 /* ZERO */, gl::ONE);
    p.blend_changed = true;
}

void blend_on_hud(Pending& p) {
    if (!cap_enabled(gl::BLEND)) return;
    if (!p.blend_changed) blend_funcs(p.blend);
    // Keep the panel's alpha meaningful: coverage accumulates.
    glr.glBlendFuncSeparate(p.blend[0], p.blend[1], gl::ONE, gl::ONE_MINUS_SRC_ALPHA);
    p.blend_changed = true;
}

// Health bars and damage numbers in a draw of the HUD go over their mobs, and
// the rest of it on the panel. False when there are none in it.
bool draw_world_ui(Pending& p, GLenum mode, GLsizei count, const DrawElements& elements) {
    if (!p.program || p.program->ui_matrix < 0 || mode != gl::TRIANGLES || !elements.indexed || elements.base_vertex ||
        !g_mono.valid || !g_eye_valid || g_eye_frame != g_frame)
        return false;
    world_ui::HudDraw draw;
    for (UniformPatch& patch : p.program->patches) {
        if (patch.location != p.program->ui_matrix) continue;
        if (!patch.have_mono) fetch_mono(t.program, patch);
        draw.matrix_location = patch.location;
        draw.matrix = mat_at(patch.mono);
    }
    if (t.vao < 0) glr.glGetIntegerv(gl::VERTEX_ARRAY_BINDING, &t.vao);
    draw.frame = g_frame;
    draw.program = t.program;
    draw.vao = t.vao;
    draw.array_buffer = t.buffers[buffer_slot(gl::ARRAY_BUFFER)];
    draw.tex2d = t.tex2d;
    draw.tex2d_array = t.tex2d_array;
    draw.units = kUnits;
    draw.count = count;
    draw.type = elements.type;
    draw.indices = elements.indices;
    draw.width = g_window_w;
    draw.height = g_window_h;
    draw.projection = g_mono.projection;
    draw.view = g_mono.view;
    for (int e = 0; e < 2; ++e) {
        draw.eye_from_mono[e] = g_eye[e].mvp_fix;
        draw.eye_fbo[e] = g_eye_targets[e].fbo();
    }
    draw.hud_fbo = g_hud.fbo();
    if (!world_ui::find(draw)) return false;
    blend_over_eye(p);
    world_ui::draw_in_eyes(draw);
    blend_on_hud(p);
    world_ui::draw_rest(draw);
    return true;
}

}  // namespace

bool draw_second(GLenum mode, GLsizei count, const DrawElements& elements) {
    Pending& p = g_pending;
    if (p.kind == Kind::Hud && draw_world_ui(p, mode, count, elements)) return false;
    if (p.kind == Kind::WorldText) {
        blend_over_eye(p);
        glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, g_eye_targets[0].fbo());
        set_patches(*p.program, 0);
        p.again = 1;
        return true;
    }
    switch (p.kind) {
        case Kind::Target: {
            if (p.first == 1) {
                settle_fb();
                restore_textures(p);
                break;
            }
            glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, g_fbos[t.draw_fb].twin);
            t.held_fb = true;
            remap_textures(p);
            break;
        }
        case Kind::Composite:
            glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, g_eye_targets[1].fbo());
            remap_textures(p);
            break;
        case Kind::Hud:
            glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, g_hud.fbo());
            blend_on_hud(p);
            break;
        default:
            break;
    }
    if (p.ubo_index >= 0) bind_eye_ubo(p, 1 - p.first);
    if (p.program && p.kind != Kind::Hud && !p.program->patches.empty()) set_patches(*p.program, 1 - p.first);
    return true;
}

bool draw_more() {
    Pending& p = g_pending;
    if (p.again <= 0) return false;
    --p.again;
    glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, g_eye_targets[1].fbo());
    set_patches(*p.program, 1);
    return true;
}

void draw_finish() {
    Pending& p = g_pending;
    if (p.kind != Kind::Target) {
        glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, real_fb(t.draw_fb));
        settle_ubo();
    } else if (census::capturing()) {
        settle();  // the renderer log should show Hytale's own bindings
    }
    restore_textures(p);
    if (p.blend_changed) glr.glBlendFuncSeparate(p.blend[0], p.blend[1], p.blend[2], p.blend[3]);
    if (p.program && p.kind != Kind::Hud && !p.program->patches.empty()) restore_patches(*p.program);
    if (p.kind == Kind::Composite) copy_left_eye();
    if (p.kind == Kind::Hud || p.kind == Kind::WorldText) g_hud_since_composite = true;
    g_pending = Pending{};
}

void after_clear(GLbitfield mask) {
    if (!active()) return;
    if (t.draw_fb == 0) {
        if (g_composited && (mask & gl::COLOR_BUFFER_BIT)) clear_ours(g_hud.fbo(), true, (mask & gl::DEPTH_BUFFER_BIT) != 0);
        return;
    }
    FboInfo* info = classify(gl::DRAW_FRAMEBUFFER, t.draw_fb);
    if (!info) return;
    glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, info->twin);
    glr.glClear(mask);
    glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, real_fb(t.draw_fb));
}

void after_clear_buffer(GLenum buffer, GLint drawbuffer, const void* value, int kind) {
    if (!active() || t.draw_fb == 0) return;
    FboInfo* info = classify(gl::DRAW_FRAMEBUFFER, t.draw_fb);
    if (!info) return;
    glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, info->twin);
    if (kind == 0) glr.glClearBufferfv(buffer, drawbuffer, static_cast<const GLfloat*>(value));
    else if (kind == 1) glr.glClearBufferiv(buffer, drawbuffer, static_cast<const GLint*>(value));
    else glr.glClearBufferuiv(buffer, drawbuffer, static_cast<const GLuint*>(value));
    glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, real_fb(t.draw_fb));
}

void after_clear_buffer_fi(GLenum buffer, GLint drawbuffer, GLfloat depth, GLint stencil) {
    if (!active() || t.draw_fb == 0) return;
    FboInfo* info = classify(gl::DRAW_FRAMEBUFFER, t.draw_fb);
    if (!info) return;
    glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, info->twin);
    glr.glClearBufferfi(buffer, drawbuffer, depth, stencil);
    glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, real_fb(t.draw_fb));
}

void after_blit(GLint sx0, GLint sy0, GLint sx1, GLint sy1, GLint dx0, GLint dy0, GLint dx1, GLint dy1, GLbitfield mask,
                GLenum filter) {
    if (!active()) return;
    FboInfo* read = classify(gl::READ_FRAMEBUFFER, t.read_fb);
    GLuint draw_twin = 0;
    bool composite = false;
    if (t.draw_fb != 0) {
        FboInfo* draw = classify(gl::DRAW_FRAMEBUFFER, t.draw_fb);
        if (!draw) return;
        draw_twin = draw->twin;
    } else {
        if (!read || !g_world_drawn || !(mask & gl::COLOR_BUFFER_BIT)) return;
        composite = true;
        begin_composite();
        draw_twin = g_eye_targets[1].fbo();
        mask = gl::COLOR_BUFFER_BIT;
    }
    glr.glBindFramebuffer(gl::READ_FRAMEBUFFER, read ? read->twin : real_fb(t.read_fb));
    glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, draw_twin);
    glr.glBlitFramebuffer(sx0, sy0, sx1, sy1, dx0, dy0, dx1, dy1, mask, filter);
    glr.glBindFramebuffer(gl::READ_FRAMEBUFFER, real_fb(t.read_fb));
    glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, real_fb(t.draw_fb));
    if (composite) copy_left_eye();
}

// The right eye's copy of a texture Hytale just cleared, if it needs clearing too.
GLuint twin_to_clear(GLuint texture) {
    if (!active() || !on_render_thread()) return 0;
    const GLuint twin = twin_of(texture);
    if (!twin || ensure_twin(texture) != twin) return 0;  // resized: sync_images fills the new one
    g_textures[texture].image_frame = g_frame;
    static bool logged = false;
    if (!logged) logf("Stereo: clearing the right eye's see-through lists along with Hytale's");
    logged = true;
    return twin;
}

void after_clear_texture(GLuint texture, GLint level, GLenum format, GLenum type, const void* data) {
    if (!glr.glClearTexImage) return;
    if (const GLuint twin = twin_to_clear(texture)) glr.glClearTexImage(twin, level, format, type, data);
}

void after_clear_texture_part(GLuint texture, GLint level, GLint x, GLint y, GLint z, GLsizei width, GLsizei height,
                              GLsizei depth, GLenum format, GLenum type, const void* data) {
    if (!glr.glClearTexSubImage) return;
    if (const GLuint twin = twin_to_clear(texture))
        glr.glClearTexSubImage(twin, level, x, y, z, width, height, depth, format, type, data);
}

void after_generate_mipmap(GLenum target) {
    if (!active() || target != gl::TEXTURE_2D || t.active_unit >= kUnits) return;
    const GLuint twin = twin_of(t.tex2d[t.active_unit]);
    if (!twin) return;
    glr.glBindTexture(gl::TEXTURE_2D, twin);
    glr.glGenerateMipmap(gl::TEXTURE_2D);
    glr.glBindTexture(gl::TEXTURE_2D, t.tex2d[t.active_unit]);
}

bool start_run(GLenum mode, const BatchedDraw& draw) {
    const Pending& p = g_pending;
    // First-person models are moved one by one.
    if (!g_follow_uniforms || !draw.draw || p.kind != Kind::Target || !p.program || p.program->first_person ||
        t.vao < 0 || census::capturing())
        return false;
    g_run = p;
    g_run_mode = mode;
    g_batch.begin(t.program);
    g_batch.add(draw);
    run_open = 1;
    ++g_stats.runs;
    ++g_stats.in_runs;
    return true;
}

bool run_draw(GLenum mode, const BatchedDraw& draw) {
    if (!draw.draw || mode != g_run_mode || !on_render_thread() || g_batch.full()) return false;
    g_batch.add(draw);
    ++g_stereo_draws;
    ++g_stats.doubled;
    ++g_stats.in_runs;
    return true;
}

void close_run(const char* why) {
    if (!on_render_thread()) return;
    ++g_run_ends[why];
    LARGE_INTEGER start, end;
    QueryPerformanceCounter(&start);
    run_open = 0;
    g_pending = g_run;
    draw_second();
    RunCalls calls;
    g_batch.replay(calls);
    // Binding a range also moves the plain binding.
    if (calls.ranges) glr.glBindBuffer(gl::UNIFORM_BUFFER, t.buffers[buffer_slot(gl::UNIFORM_BUFFER)]);
    draw_finish();
    QueryPerformanceCounter(&end);
    g_stats.draw_ticks += end.QuadPart - start.QuadPart;
    g_cost.draw_ticks += end.QuadPart - start.QuadPart;
}

bool before_uniform(GLuint program, GLint location, GLsizei count, UniformKind kind, const void* value) {
    if (!g_follow_uniforms) return false;
    if (!on_render_thread()) {
        g_forget_uniforms = true;
        return false;
    }
    if (g_forget_uniforms.load(std::memory_order_relaxed) && g_forget_uniforms.exchange(false)) {
        end_run("a uniform set elsewhere");
        g_batch.forget_uniforms();
    }
    if (count != 1 || !value || !program) {
        if (program == t.program) end_run("a uniform array");
        if (count > 1)
            g_batch.forget_uniforms(program, location, count);
        else
            g_batch.forget_uniforms(program);
        return false;
    }
    if (run_open && program == t.program) {
        // Ones we set ourselves for each eye.
        for (const UniformPatch& patch : g_run.program->patches) {
            if (location < patch.location || location >= patch.location + patch.count) continue;
            end_run("an eye's uniform");
            break;
        }
    }
    if (!g_batch.uniform(program, location, kind, value)) {
        end_run("a uniform seen for the first time");
        g_batch.uniform(program, location, kind, value);
    }
    return run_open && program == t.program;
}

void before_attribute(GLuint index, UniformKind kind, const void* value) {
    if (!g_follow_uniforms || !on_render_thread()) return;
    if (g_batch.uniform(DrawBatch::kAttributes, static_cast<int>(index), kind, value)) return;
    end_run("a vertex attribute seen for the first time");
    g_batch.uniform(DrawBatch::kAttributes, static_cast<int>(index), kind, value);
}

bool bound_in_run(GLenum target, GLuint texture) {
    if (!run_open || !on_render_thread()) return false;
    const int unit = t.active_unit;
    const uint32_t now = g_texture_deletions;
    if (target == gl::TEXTURE_2D) return t.tex2d[unit] == texture && t.tex2d_at[unit] == now;
    return target == gl::TEXTURE_2D_ARRAY && t.tex2d_array[unit] == texture && t.tex2d_array_at[unit] == now;
}

void before_bind_vertex_array(GLuint array) {
    if (run_open && on_render_thread()) g_batch.vertex_array(static_cast<GLuint>(t.vao), array);
}

void before_bind_buffer_range(GLenum target, GLuint index, GLuint buffer, GLintptr offset, GLsizeiptr size) {
    if (!run_open || !on_render_thread()) return;
    if (target != gl::UNIFORM_BUFFER || index >= DrawBatch::kRanges || static_cast<int>(index) == g_run.ubo_index ||
        static_cast<int>(index) == t.held_ubo) {
        end_run(target == gl::UNIFORM_BUFFER ? "the camera's buffer" : "glBindBufferRange");
        return;
    }
    const UboBinding& before = t.ubo[index];
    g_batch.range(static_cast<int>(index), {before.buffer, before.offset, before.size}, {buffer, offset, size});
}

void forget_uniforms(bool any_program, const char* why) {
    if (!g_follow_uniforms) return;
    if (!on_render_thread()) {
        g_forget_uniforms = true;
        return;
    }
    end_run(why);
    if (any_program)
        g_batch.forget_uniforms();
    else
        g_batch.forget_uniforms(t.program);
}

void add_draw_time(long long ticks) {
    g_stats.draw_ticks += ticks;
    ++g_stats.draws;
    g_cost.draw_ticks += ticks;
    ++g_cost.draws;
    if (!g_shadow_draw) return;
    g_shadow_draw = false;
    g_cost.shadow_ticks += ticks;
    ++g_cost.shadow_draws;
}

void add_call_time(CallKind kind, long long ticks, const char* name) {
    if (!on_render_thread()) return;
    if (ticks > g_cost.slowest_call_ticks) {
        g_cost.slowest_call_ticks = ticks;
        g_cost.slowest_call = name;
    }
    const int at = static_cast<int>(kind);
    g_cost.call_ticks[at] += ticks;
    ++g_cost.calls[at];
}

FrameCost take_frame_cost() {
    const FrameCost cost = g_cost;
    g_cost = FrameCost{};
    return cost;
}

std::string take_frame_stats() {
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    const double ms = g_stats.stereo > 0 ? 1000.0 * static_cast<double>(g_stats.draw_ticks) /
                                               static_cast<double>(frequency.QuadPart) / g_stats.stereo
                                         : 0.0;
    char text[640];
    std::snprintf(text, sizeof(text),
                  "%d frames: %d wanted 3D, %d per eye, %d composited, %d no doubled draws, %d late setup, %d camera "
                  "failed, %d no targets; %.1f ms and %lld draws (%lld doubled, %lld of them in %lld runs) per 3D frame in our "
                  "draw hooks; steady view up to "
                  "%.3f off the camera; camera turned up to %.0f degrees from your gaze, view filled in on %d frames, drawn at your gaze on %d",
                  g_stats.frames, g_stats.wanted, g_stats.stereo, g_stats.composited, g_stats.no_draws,
                  g_stats.stale_setup, g_stats.failed, g_stats.no_targets, ms,
                  g_stats.stereo > 0 ? g_stats.draws / g_stats.stereo : 0LL,
                  g_stats.stereo > 0 ? g_stats.doubled / g_stats.stereo : 0LL,
                  g_stats.stereo > 0 ? g_stats.in_runs / g_stats.stereo : 0LL,
                  g_stats.stereo > 0 ? g_stats.runs / g_stats.stereo : 0LL, g_stats.smoothed_max,
                  g_stats.turned_max * 57.29578f, g_stats.filled, g_stats.at_gaze);
    g_stats = Stats{};
    const std::string ends = take_run_ends();
    return ends.empty() ? text : text + std::string("; runs ended by ") + ends;
}

std::string summary() {
    char text[256];
    int stereo = 0;
    for (const auto& [fb, info] : g_fbos)
        if (info.stereo) ++stereo;
    std::snprintf(text, sizeof(text), "%d of %zu framebuffers per eye, render size %dx%d%s", stereo, g_fbos.size(),
                  g_main_w, g_main_h, g_readback_only ? ", camera read back" : "");
    return text;
}

}  // namespace hvr::stereo
