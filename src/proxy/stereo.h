// Real stereo: renders Hytale's own 3D frame once per eye.
//
// Each draw Hytale makes into one of its full-screen render targets runs
// twice: first as usual with the left eye's camera, then into a twin target
// with the right eye's camera. The camera comes from Hytale's SceneData
// uniform block, which we copy per eye with the headset's matrices, plus a
// few loose uniforms (projection, view, frustum corners) set per eye. The
// final composite into the window also goes to the right eye's texture, and
// everything Hytale draws after it (the HUD and menus) is copied onto a
// transparent panel for the headset.
#pragma once

#include <string>

#include "../core/draw_batch.h"
#include "../core/vrmath.h"
#include "gl_api.h"

namespace hvr::stereo {

// --- From the VR session (render thread) ---

struct EyeSetup {
    Mat4 headset_projection[2];  // GetProjectionMatrix, any near/far
    Mat4 eye_to_head[2];         // GetEyeToHeadTransform
    Mat4 head;                   // headset pose in Hytale's axes, relative to where the camera sits
    float world_scale = 1;       // world units per meter
    bool no_occlusion = false;   // skip Hytale's occluder pass, so terrain behind other terrain is drawn too
    bool draw_at_gaze = true;    // Hytale draws what's where the head points
    bool smooth_shading = true;  // more spots per pixel in shadows and corners
    bool crisp_shadows = true;   // narrower soft edges on sun shadows
    bool corner_shading = true;  // Hytale's darkening in corners
    bool batch_draws = true;     // draw runs of things for one eye, then the other (see start_run)
    // Where the head's neutral spot sits, horizontally, in world units. When
    // world_locked it's a fixed world position (x, z), so the view stays put
    // while the character catches up; otherwise it's an offset from the camera.
    Vec3 anchor;
    bool world_locked = false;
    // Hytale's first-person arms and held item, stuck to the head; hidden when false.
    bool show_arms = false;
    // Hytale's hand and held item carried by a controller instead: its grip
    // relative to the headset (meters), and how big they're drawn.
    bool hytale_hand = false;
    bool grip_valid[2] = {};
    Mat4 grip[2];  // [0] left hand
    int item_hand = 1;
    enum class Held { Other, Bow, Food, Block, Aimed, Crossbow, Shield } held = Held::Other;  // what the plugin says is held
    bool offhand_shield = false;  // and whether the item in the other hand is a shield
    float item_size = 1;
    // Items we draw from their own models, by hand: Hytale's drawing of them
    // is hidden, and its effects go to own_place: from the model's own units to
    // the headset's space (meters). For the item hand's, how far
    // it goes past the grip and behind it (world units), and its item_fixes key.
    bool own_item[2] = {};
    float own_reach = 0, own_tail = 0;
    Mat4 own_place[2];
    bool own_placed[2] = {};
    int own_model = 0;
    // Your character's hands: each palm from the head (meters), how many
    // meters a model unit is, and where the hand and its item point sit in the
    // palm's frame (model units). Held items go where Hytale's hand holds them.
    Mat4 palm[2];
    float arm_unit = 1.0f / 32.0f;
    bool hand_valid = false, attachment_valid = false;
    Mat4 hand, attachment;  // the item hand's
    // Smooths small, quick wobbles out of Hytale's camera position (bobbing,
    // sway), while still following walking, jumping and falling.
    bool steady = true;
    // Holding on to a block: the view sits where the hand that has the hold is
    // at that spot. held_at: the spot, in Hytale's world. hold_hand: that hand from
    // the head's neutral position (world units, Hytale's axes).
    bool holding = false;
    Vec3 held_at, hold_hand;
    // Raises the view this many world units (undoing Hytale's own crouch drop
    // while you crouch for real).
    float lift = 0;
};

// Turns stereo on for the coming frames, with this frame's poses.
void set_eyes(const EyeSetup& setup);
void disable();
bool wanted();

// At swap: whether the frame just drawn was rendered per eye, and its
// textures (window-sized RGBA8). hud is premultiplied alpha.
struct FrameResult {
    bool stereo = false;
    GLuint eye_texture[2] = {};
    GLuint eye_fbo[2] = {};
    GLuint hud_texture = 0;
    GLuint hud_fbo = 0;
    bool page = false;       // one of Hytale's full screens (map, chapters) is on the panel
    bool map_tiles = false;  // squares of its map were drawn
    Mat4 map_view;           // and from chunks (x, z) to where on the map they went, in clip space
    int width = 0, height = 0;
    // The depth Hytale drew the world (and the held item) into this frame, per
    // eye, so your hands can be drawn in it and hide behind blocks: its
    // framebuffer and size, the depth test to use, and the projection (from the
    // head, world units) whose depths match it.
    bool item_depth = false;
    GLuint item_fbo[2] = {};
    int item_width = 0, item_height = 0;
    GLint item_depth_func = 0;
    Mat4 item_projection[2];
};
FrameResult end_frame(int window_w, int window_h);
// What the last frame's eyes were drawn with: Hytale's shading buffer (corner
// shading in red, depth in green and blue, shadow in alpha), 0 when it had
// none, and where the eyes and Hytale's camera were.
struct EyeReport {
    GLuint shading[2] = {};
    int shading_width = 0, shading_height = 0;
    Mat4 view[2], projection[2], camera_view;
    Vec3 camera;
};
EyeReport eye_report();
// Whether Hytale drew an item in each hand last frame (two daggers, say).
bool offhand_item();
// The model of the item in your hand lately (0 for none), and the fixes to
// apply to held items, as in Settings::item_fixes.
int held_item_model();
// Whether that item is much longer than wide (meat on a bone, say).
bool held_item_slender();
// World units from your grip to the held item's far end (a blade's tip), 0
// when it isn't known.
float held_item_reach();
// And from your grip down to its handle's end.
float held_item_tail();
void set_item_fixes(const std::string& fixes);
// The HUD target for the menu to draw into this frame (0 when not stereo).
GLuint hud_fbo_this_frame();

// The boat you're in, as Hytale drew it last frame: its matrix, from the boat
// model's units to blocks from Hytale's camera. Only looked for once wanted.
void want_boat(bool wanted);
bool own_boat(Mat4& body);
// Hytale's own camera this frame, read from SceneData: rotation-only view
// (camera-relative), forward direction. Valid once a stereo frame ran.
bool engine_camera(Mat4& view, Vec3& forward, Vec3& position);
Mat4 engine_projection();  // when engine_camera is true
// Where the view's neutral spot sat from Hytale's camera last frame (world
// units, Hytale's axes): the steady view's offset, plus lift.
Vec3 view_offset();

// --- Hooks ---

bool active();  // stereo drawing is on this frame

void on_bind_texture(GLenum target, GLuint texture);
void on_active_texture(GLenum unit);
void on_bind_textures(GLuint first, GLsizei count, const GLuint* textures);
void on_bind_texture_unit(GLuint unit, GLuint texture);
void on_tex_buffer(GLuint buffer);  // for the buffer texture bound now
void on_bind_image_texture(GLuint unit, GLuint texture, GLint level, GLboolean layered, GLint layer, GLenum access,
                           GLenum format);
void on_bind_framebuffer(GLenum target, GLuint framebuffer);
void on_bind_vertex_array(GLuint array);
void on_use_program(GLuint program);
void on_link(GLuint program);
void on_shader_source(GLuint shader, const std::string& source);
void on_model_matrix(GLuint program, GLint location, const GLfloat* value);  // untransposed 4x4
void on_uniform_block_binding(GLuint program, GLuint index, GLuint binding);
void on_bind_buffer(GLenum target, GLuint buffer);
void on_bind_buffer_range(GLenum target, GLuint index, GLuint buffer, GLintptr offset, GLsizeiptr size);
void on_buffer_data(GLuint buffer, GLsizeiptr size, const void* data);
void on_buffer_sub_data(GLuint buffer, GLintptr offset, GLsizeiptr size, const void* data);
void on_map(GLuint buffer, GLintptr offset, GLsizeiptr length, GLbitfield access, void* pointer);
void on_flush(GLuint buffer, GLintptr offset, GLsizeiptr length);  // relative to the mapped range
void on_unmap(GLuint buffer);
void on_delete_buffers(GLsizei count, const GLuint* buffers);  // before the real one
GLuint buffer_bound(GLenum target);
GLuint current_program();
void on_uniform(GLuint program, GLint location, GLsizei count, const GLfloat* value, int floats_each);
void on_uniform_2i(GLuint program, GLint location, GLint y);
void on_draw_buffers(GLsizei count, const GLenum* buffers);
void on_delete_framebuffers(GLsizei count, const GLuint* framebuffers);
// Hytale attached, resized or deleted a texture or framebuffer.
void on_layout_change();                      // something was resized, no telling what
void on_texture_change(GLuint texture);       // resized
void on_delete_textures(GLsizei count, const GLuint* textures);  // call before the real function
void on_bound_texture_change(GLenum target);  // the same, for the texture bound to target
void on_attach(GLuint framebuffer, GLenum point, GLuint texture);  // texture 0: anything else
void on_attach_bound(GLenum target, GLenum point, GLuint texture);
// Blend, scissor and rasterizer-discard changes, tracked to avoid asking the driver.
void on_enable(GLenum cap, bool on);
void on_blend_func(GLenum src_rgb, GLenum dst_rgb, GLenum src_alpha, GLenum dst_alpha);

// Draw doubling. Returns true when the draw must run a second time: call
// draw, draw_second(), draw again while that and then draw_more() return true,
// then draw_finish(). When it returns false nothing was changed.
//
// To halve the switching between the eyes' targets, the driver is left on the
// eye drawn last (right eye's framebuffer and camera block), and the next draw
// starts there. settle() puts Hytale's own bindings back; call it before
// anything that isn't a doubled draw uses the draw framebuffer or runs a
// shader. It's nearly free when there's nothing to put back.
bool draw_begin(GLenum mode, GLsizei count);
void settle();
// What an indexed draw reads its indices from, so a held item's mesh can be
// read back. indexed is false for draws without indices.
struct DrawElements {
    bool indexed = false;
    GLenum type = 0;                  // UNSIGNED_BYTE, UNSIGNED_SHORT or UNSIGNED_INT
    const void* indices = nullptr;    // offset into the element buffer
    GLint base_vertex = 0;
};
// elements is only for draws whose vertices may be picked apart (the HUD's).
bool draw_second(GLenum mode = 0, GLsizei count = 0, const DrawElements& elements = {});
bool draw_more();
// Around each draw: moves a piece of Hytale's first person into the hand (or
// hides it), and puts Hytale's own matrix back after. count is the draw's
// index (or vertex) count.
bool move_first_person(GLsizei count, const DrawElements& elements);
void restore_first_person();
// True for draws that should not run at all in VR (Hytale's occluders).
bool skip_draw(GLenum mode);
// After a draw that ran once: undoes what draw_begin changed for Hytale's culling pass.
void restore_culling();
void draw_finish();

// Runs of draws (core/draw_batch.h). Instead of drawing for the second eye right
// away, start_run (after draw_begin and the first draw) puts it off, and
// run_draw adds the draws that follow; both return false when the draw can't
// wait. end_run then draws them all for the second eye. It has to come before
// Hytale changes or asks for anything but the few things followed below; every
// GL function it gets from us does that first (see guard in gl_hooks.h).
extern volatile int32_t run_open;
// `why` names what ended it, for the log.
void close_run(const char* why);
inline void end_run(const char* why) {
    if (run_open) close_run(why);
}
bool start_run(GLenum mode, const BatchedDraw& draw);
bool run_draw(GLenum mode, const BatchedDraw& draw);
// Call before the real function. True when the run goes on, and nothing else here cares about the value.
bool before_uniform(GLuint program, GLint location, GLsizei count, UniformKind kind, const void* value);
void before_attribute(GLuint index, UniformKind kind, const void* value);
void before_bind_vertex_array(GLuint array);
// Whether Hytale has this bound already (while a run is open), so that binding it again changes nothing.
bool bound_in_run(GLenum target, GLuint texture);
void before_bind_buffer_range(GLenum target, GLuint index, GLuint buffer, GLintptr offset, GLsizeiptr size);
// A uniform may have been set in a way before_uniform didn't see, in the program in use or in any.
void forget_uniforms(bool any_program, const char* why);

// Clears and blits on stereo targets are repeated on their twins.
void after_clear(GLbitfield mask);
void after_clear_buffer(GLenum buffer, GLint drawbuffer, const void* value, int kind);  // kind 0 fv, 1 iv, 2 uiv
void after_clear_buffer_fi(GLenum buffer, GLint drawbuffer, GLfloat depth, GLint stencil);
void after_blit(GLint sx0, GLint sy0, GLint sx1, GLint sy1, GLint dx0, GLint dy0, GLint dx1, GLint dy1, GLbitfield mask,
                GLenum filter);
void after_generate_mipmap(GLenum target);
void after_clear_texture(GLuint texture, GLint level, GLenum format, GLenum type, const void* data);
void after_clear_texture_part(GLuint texture, GLint level, GLint x, GLint y, GLint z, GLsizei width, GLsizei height,
                              GLsizei depth, GLenum format, GLenum type, const void* data);

std::string summary();
// Why recent frames were or weren't drawn per eye; resets the counts.
std::string take_frame_stats();
void add_draw_time(long long ticks);  // QueryPerformanceCounter ticks spent in a wrapped draw

// One frame's draws, in QueryPerformanceCounter ticks: all of them, those into
// shadow maps, and the time spent asking the driver about textures and
// framebuffers (part of the draws' time when a draw needed it).
//
// And Hytale's other slow calls, which it makes the most of while a world loads:
// sending textures and buffers, building shaders, and waiting for the GPU.
enum class CallKind { Upload, Shader, Wait };
struct FrameCost {
    long long draw_ticks = 0, shadow_ticks = 0, check_ticks = 0;
    int draws = 0, shadow_draws = 0, checks = 0;
    long long call_ticks[3] = {};
    int calls[3] = {};
    long long slowest_call_ticks = 0;  // of those, the slowest one
    const char* slowest_call = "none";
};
void add_call_time(CallKind kind, long long ticks, const char* name);
FrameCost take_frame_cost();  // since the last call

// Virtual back buffer: Hytale's window drawing goes to an offscreen buffer of
// this size (0 turns it off). Returns whether it's on.
bool set_virtual_backbuffer(int width, int height);
GLuint virtual_backbuffer();  // 0 when off
// Binds "the window" again for whatever Hytale has bound as it, after a change.
void rebind_window();
// Scales it into the real window. Call at swap, after everything is drawn.
void present_virtual_backbuffer(int window_w, int window_h);
// glDrawBuffer/glReadBuffer while "the window" is bound: BACK becomes the
// buffer's color attachment.
GLenum map_color_buffer(bool draw, GLenum mode);
int render_width();  // Hytale's 3D resolution as last seen, 0 before
// Hytale's viewport width when it last drew to "the window", 0 before.
void on_viewport(GLsizei width);
int window_viewport_width();

}  // namespace hvr::stereo
