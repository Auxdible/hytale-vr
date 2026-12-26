#include "view_fill.h"

#include <algorithm>

#include "log.h"
#include "vr_scene.h"

namespace hvr::view_fill {
namespace {

// Kept at half size: it's only seen toward the edge of your view.
EyeTarget g_kept[2];
Frame g_kept_frame;
bool g_have = false;
int g_last = -1000;  // the last frame seen

// A few degrees of turn don't count: the camera always trails your head a little.
constexpr float kSettled = 0.09f;
// Past this many world units the kept picture is of somewhere else.
constexpr float kMoved = 4.0f;
constexpr int kMissed = 5;  // frames without the world before it's forgotten

GLuint g_program = 0, g_vao = 0;
GLint g_camera = -1, g_eye = -1, g_kept_camera = -1, g_picture = -1;
bool g_failed = false;

const char* const kVertex = R"(#version 330 core
out vec2 spot;
void main() {
    spot = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 4.0 - 1.0;
    gl_Position = vec4(spot, 0.0, 1.0);
}
)";
// The matrices take a spot in this eye's picture to Hytale's now, to the kept
// picture and to Hytale's when that was kept.
const char* const kFragment = R"(#version 330 core
in vec2 spot;
out vec4 color;
uniform mat4 uCamera, uEye, uKeptCamera;
uniform sampler2D uPicture;
float past(vec4 at) {
    return at.w < 0.001 ? 1000.0 : max(abs(at.x), abs(at.y)) / at.w - 1.0;
}
void main() {
    vec4 from = vec4(spot, 1.0, 0.0);
    // Faded in from Hytale's edge outward, where whole chunks still stick out.
    float missing = smoothstep(0.0, 0.08, past(uCamera * from));
    vec4 at = uEye * from;
    float known = smoothstep(0.0, 0.01, -past(at)) * step(past(uKeptCamera * from), 0.0);
    if (missing * known <= 0.0) discard;
    color = vec4(textureLod(uPicture, at.xy / at.w * 0.5 + 0.5, 0.0).rgb, missing * known);
}
)";

GLuint compile(GLenum type, const char* source) {
    const GLuint shader = glr.glCreateShader(type);
    glr.glShaderSource(shader, 1, &source, nullptr);
    glr.glCompileShader(shader);
    return shader;
}

bool ready() {
    if (g_program || g_failed) return g_program != 0;
    const GLuint vertex = compile(gl::VERTEX_SHADER, kVertex), fragment = compile(gl::FRAGMENT_SHADER, kFragment);
    const GLuint program = glr.glCreateProgram();
    glr.glAttachShader(program, vertex);
    glr.glAttachShader(program, fragment);
    glr.glLinkProgram(program);
    glr.glDeleteShader(vertex);
    glr.glDeleteShader(fragment);
    GLint ok = 0;
    glr.glGetProgramiv(program, gl::LINK_STATUS, &ok);
    if (!ok) {
        g_failed = true;
        logf("View: couldn't build the shader that fills in your view while you attack");
        return false;
    }
    g_program = program;
    g_camera = glr.glGetUniformLocation(program, "uCamera");
    g_eye = glr.glGetUniformLocation(program, "uEye");
    g_kept_camera = glr.glGetUniformLocation(program, "uKeptCamera");
    g_picture = glr.glGetUniformLocation(program, "uPicture");
    glr.glGenVertexArrays(1, &g_vao);
    return true;
}

void keep(const Frame& frame) {
    const int width = std::max(1, frame.width / 2), height = std::max(1, frame.height / 2);
    g_have = false;
    glr.glDisable(gl::SCISSOR_TEST);
    glr.glDisable(gl::FRAMEBUFFER_SRGB);
    glr.glColorMask(gl::TRUE_, gl::TRUE_, gl::TRUE_, gl::TRUE_);
    for (int e = 0; e < 2; ++e) {
        if (!g_kept[e].resize(width, height)) return;
        glr.glBindFramebuffer(gl::READ_FRAMEBUFFER, frame.fbo[e]);
        glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, g_kept[e].fbo());
        glr.glBlitFramebuffer(0, 0, frame.width, frame.height, 0, 0, width, height, gl::COLOR_BUFFER_BIT, gl::LINEAR);
    }
    g_kept_frame = frame;
    g_have = true;
}

void fill(const Frame& frame) {
    glr.glDisable(gl::SCISSOR_TEST);
    glr.glDisable(gl::FRAMEBUFFER_SRGB);
    glr.glDisable(gl::DEPTH_TEST);
    glr.glDisable(gl::STENCIL_TEST);
    glr.glDisable(gl::CULL_FACE);
    glr.glEnable(gl::BLEND);
    glr.glBlendEquation(gl::FUNC_ADD);
    glr.glBlendFuncSeparate(gl::SRC_ALPHA, gl::ONE_MINUS_SRC_ALPHA, 0 /* ZERO */, gl::ONE);
    glr.glColorMask(gl::TRUE_, gl::TRUE_, gl::TRUE_, gl::TRUE_);
    glr.glDepthMask(gl::FALSE_);
    glr.glViewport(0, 0, frame.width, frame.height);
    glr.glUseProgram(g_program);
    glr.glBindVertexArray(g_vao);
    glr.glActiveTexture(gl::TEXTURE0);
    glr.glBindSampler(0, 0);
    glr.glUniform1i(g_picture, 0);
    const Frame& kept = g_kept_frame;
    for (int e = 0; e < 2; ++e) {
        const Mat4 &p = frame.eye_projection[e], &v = frame.eye_view[e];
        const Mat4 camera = between_pictures(frame.camera_projection, frame.camera_view, p, v);
        const Mat4 eye = between_pictures(kept.eye_projection[e], kept.eye_view[e], p, v);
        const Mat4 kept_camera = between_pictures(kept.camera_projection, kept.camera_view, p, v);
        glr.glUniformMatrix4fv(g_camera, 1, gl::FALSE_, camera.m);
        glr.glUniformMatrix4fv(g_eye, 1, gl::FALSE_, eye.m);
        glr.glUniformMatrix4fv(g_kept_camera, 1, gl::FALSE_, kept_camera.m);
        glr.glBindTexture(gl::TEXTURE_2D, g_kept[e].texture());
        glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, frame.fbo[e]);
        glr.glDrawArrays(gl::TRIANGLES, 0, 3);
    }
}

}  // namespace

bool step(const Frame& frame) {
    if (frame.number - g_last > kMissed) g_have = false;
    g_last = frame.number;
    const float past = view_past_edge(frame.camera_projection, frame.camera_view, frame.eye_projection, frame.eye_view);
    if (past <= 0 || frame.turned < kSettled) {
        keep(frame);
        return false;
    }
    if (!g_have || length(frame.camera - g_kept_frame.camera) > kMoved || !ready()) return false;
    fill(frame);
    return true;
}

}  // namespace hvr::view_fill
