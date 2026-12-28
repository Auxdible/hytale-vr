#include "vr_scene.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <vector>

#include "avatar.h"
#include "log.h"

namespace hvr {
namespace {

const char* kVertex = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aUv;
uniform mat4 uMvp;
uniform mat4 uModel;
uniform vec4 uUvRect;
out vec2 vUv;
out vec3 vWorld;
void main() {
    vUv = uUvRect.xy + aUv * uUvRect.zw;
    vWorld = (uModel * vec4(aPos, 1.0)).xyz;
    gl_Position = uMvp * vec4(aPos, 1.0);
}
)";

// Modes: 0 screen, 1 solid, 2 floor, 3 sky, 4 screen glow, 5 pointer dot, 6 HUD (premultiplied),
// 7 vignette (vWorld.xy is the offset from the view's center in clip units), 8 character skin,
// 9 a blade's streak (vUv.x how much it shows, vUv.y from the grip side to the tip).
const char* kFragment = R"(#version 330 core
in vec2 vUv;
in vec3 vWorld;
uniform int uMode;
uniform vec4 uColor;
uniform vec3 uEye;
uniform vec2 uSize;
uniform float uLight;
uniform sampler2D uTex;
out vec4 oColor;

float roundedBox(vec2 p, vec2 extent, float r) {
    vec2 q = abs(p) - extent + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

void main() {
    if (uMode == 0) {
        vec2 p = (vUv - 0.5) * uSize;
        float d = roundedBox(p, uSize * 0.5, 0.03);
        float edge = 1.0 - smoothstep(-0.004, 0.0, d);
        oColor = vec4(texture(uTex, vUv).rgb, edge);
    } else if (uMode == 1) {
        oColor = uColor;
    } else if (uMode == 2) {
        vec2 cell = vWorld.xz;
        vec2 grid = abs(fract(cell - 0.5) - 0.5) / fwidth(cell);
        float line = 1.0 - min(min(grid.x, grid.y), 1.0);
        float fade = exp(-0.09 * length(vWorld.xz - uEye.xz));
        vec3 base = vec3(0.035, 0.04, 0.05);
        vec3 color = mix(base, vec3(0.20, 0.24, 0.30), line * 0.6);
        oColor = vec4(color, fade * 0.95);
    } else if (uMode == 3) {
        vec3 dir = normalize(vWorld - uEye);
        float up = smoothstep(-0.25, 0.8, dir.y);
        vec3 horizon = vec3(0.045, 0.05, 0.065);
        vec3 zenith = vec3(0.008, 0.010, 0.016);
        oColor = vec4(mix(horizon, zenith, up), 1.0);
    } else if (uMode == 4) {
        vec2 p = (vUv - 0.5) * uSize;
        float d = roundedBox(p, uSize * 0.5 / 1.25, 0.05);
        float glow = exp(-max(d, 0.0) * 5.0) * 0.22;
        oColor = vec4(uColor.rgb, glow);
    } else if (uMode == 6) {
        oColor = texture(uTex, vUv);
    } else if (uMode == 8) {
        // A bow's string carries its glow on its u (see blocky::glowing).
        float steps = floor((vUv.x + 0.5) * 0.5);
        vec4 skin = texture(uTex, vec2(vUv.x - 2.0 * steps, vUv.y));
        if (skin.a < 0.5) discard;
        vec3 n = normalize(cross(dFdx(vWorld), dFdy(vWorld)));
        float light = 0.62 + 0.38 * abs(dot(n, normalize(vec3(0.35, 1.0, 0.45))));
        // Lit up it shows in the dark too.
        oColor = vec4(mix(skin.rgb * light * uLight, vec3(1.0, 0.86, 0.42) * (0.55 + 0.45 * light), steps / 16.0 * 0.85), 1.0);
    } else if (uMode == 9) {
        // Brightest near the tip, soft at both edges.
        float body = smoothstep(0.0, 0.75, vUv.y) * (1.0 - smoothstep(0.93, 1.0, vUv.y));
        oColor = vec4(uColor.rgb * max(uLight, 0.35), uColor.a * vUv.x * body);
    } else if (uMode == 7) {
        float r = length(vWorld.xy);
        // uColor.g set: a spyglass lens of radius uColor.r with a sharp rim.
        // Otherwise the comfort vignette. A light one stays at the edge; only a
        // strong one closes in, or it looks like a dark mist around your head.
        float inner = uColor.g > 0.5 ? uColor.r : mix(0.85, 0.45, smoothstep(0.4, 0.8, uColor.a));
        float outer = uColor.g > 0.5 ? uColor.r + 0.05 : inner + 0.6;
        oColor = vec4(0.0, 0.0, 0.0, uColor.a * smoothstep(inner, outer, r));
    } else {
        float r = length(vUv - 0.5) * 2.0;
        float ring = smoothstep(1.0, 0.8, r);
        oColor = vec4(uColor.rgb, uColor.a * ring);
    }
}
)";

struct Vertex {
    float x, y, z, u, v;
};

// Offsets into the vertex buffer.
constexpr int kQuadFirst = 0, kQuadCount = 6;
constexpr int kFloorFirst = 6, kFloorCount = 6;
constexpr int kCubeFirst = 12, kCubeCount = 36;

std::vector<Vertex> build_geometry() {
    std::vector<Vertex> v;
    // Unit quad in XY, facing +Z, uv origin bottom left.
    const Vertex quad[6] = {{-0.5f, -0.5f, 0, 0, 0}, {0.5f, -0.5f, 0, 1, 0}, {0.5f, 0.5f, 0, 1, 1},
                            {-0.5f, -0.5f, 0, 0, 0}, {0.5f, 0.5f, 0, 1, 1},  {-0.5f, 0.5f, 0, 0, 1}};
    v.insert(v.end(), quad, quad + 6);
    // Floor at y = 0, 60 m across.
    const float f = 30.0f;
    const Vertex floor[6] = {{-f, 0, -f, 0, 0}, {-f, 0, f, 0, 1}, {f, 0, f, 1, 1},
                             {-f, 0, -f, 0, 0}, {f, 0, f, 1, 1},  {f, 0, -f, 1, 0}};
    v.insert(v.end(), floor, floor + 6);
    // Unit cube.
    const float c[8][3] = {{-.5f, -.5f, -.5f}, {.5f, -.5f, -.5f}, {.5f, .5f, -.5f}, {-.5f, .5f, -.5f},
                           {-.5f, -.5f, .5f},  {.5f, -.5f, .5f},  {.5f, .5f, .5f},  {-.5f, .5f, .5f}};
    const int faces[6][4] = {{4, 5, 6, 7}, {1, 0, 3, 2}, {5, 1, 2, 6}, {0, 4, 7, 3}, {7, 6, 2, 3}, {0, 1, 5, 4}};
    for (const auto& face : faces) {
        const int order[6] = {0, 1, 2, 0, 2, 3};
        for (int i : order) v.push_back({c[face[i]][0], c[face[i]][1], c[face[i]][2], 0, 0});
    }
    return v;
}

GLuint compile(GLenum type, const char* source) {
    GLuint shader = glr.glCreateShader(type);
    glr.glShaderSource(shader, 1, &source, nullptr);
    glr.glCompileShader(shader);
    GLint ok = 0;
    glr.glGetShaderiv(shader, gl::COMPILE_STATUS, &ok);
    if (!ok) {
        char text[1024] = {};
        glr.glGetShaderInfoLog(shader, sizeof(text), nullptr, text);
        logf("VR scene shader failed: %s", text);
        glr.glDeleteShader(shader);
        return 0;
    }
    return shader;
}

// Rotation that points local -Z along a direction, plus translation.
Mat4 aim(Vec3 position, Vec3 forward) {
    const Vec3 back = normalize(forward * -1.0f);
    Vec3 up{0, 1, 0};
    if (std::fabs(dot(up, back)) > 0.98f) up = {1, 0, 0};
    const Vec3 right = normalize(cross(up, back));
    const Vec3 true_up = cross(back, right);
    Mat4 m;
    m.at(0, 0) = right.x, m.at(1, 0) = right.y, m.at(2, 0) = right.z;
    m.at(0, 1) = true_up.x, m.at(1, 1) = true_up.y, m.at(2, 1) = true_up.z;
    m.at(0, 2) = back.x, m.at(1, 2) = back.y, m.at(2, 2) = back.z;
    m.at(0, 3) = position.x, m.at(1, 3) = position.y, m.at(2, 3) = position.z;
    return m;
}

}  // namespace

bool EyeTarget::resize(int width, int height) {
    if (fbo_ && width == width_ && height == height_) return true;
    // Keep the framebuffer's name: Hytale may hold on to it (the window
    // buffer), so only its images are replaced.
    GLuint keep = fbo_;
    fbo_ = 0;
    destroy();
    fbo_ = keep;
    width_ = width;
    height_ = height;
    glr.glGenTextures(1, &color_);
    glr.glBindTexture(gl::TEXTURE_2D, color_);
    glr.glTexImage2D(gl::TEXTURE_2D, 0, static_cast<GLint>(gl::RGBA8), width, height, 0, gl::RGBA, gl::UNSIGNED_BYTE, nullptr);
    glr.glTexParameteri(gl::TEXTURE_2D, gl::TEXTURE_MIN_FILTER, static_cast<GLint>(gl::LINEAR));
    glr.glTexParameteri(gl::TEXTURE_2D, gl::TEXTURE_MAG_FILTER, static_cast<GLint>(gl::LINEAR));
    glr.glTexParameteri(gl::TEXTURE_2D, gl::TEXTURE_MAX_LEVEL, 0);
    glr.glGenRenderbuffers(1, &depth_);
    glr.glBindRenderbuffer(gl::RENDERBUFFER, depth_);
    glr.glRenderbufferStorage(gl::RENDERBUFFER, gl::DEPTH24_STENCIL8, width, height);
    if (!fbo_) glr.glGenFramebuffers(1, &fbo_);
    glr.glBindFramebuffer(gl::FRAMEBUFFER, fbo_);
    glr.glFramebufferTexture2D(gl::FRAMEBUFFER, gl::COLOR_ATTACHMENT0, gl::TEXTURE_2D, color_, 0);
    glr.glFramebufferRenderbuffer(gl::FRAMEBUFFER, gl::DEPTH_STENCIL_ATTACHMENT, gl::RENDERBUFFER, depth_);
    const bool complete = glr.glCheckFramebufferStatus(gl::FRAMEBUFFER) == gl::FRAMEBUFFER_COMPLETE;
    if (!complete) logf("Eye render target %dx%d is incomplete", width, height);
    return complete;
}

void EyeTarget::destroy() {
    if (fbo_) glr.glDeleteFramebuffers(1, &fbo_);
    if (color_) glr.glDeleteTextures(1, &color_);
    if (depth_) glr.glDeleteRenderbuffers(1, &depth_);
    fbo_ = color_ = depth_ = 0;
    width_ = height_ = 0;
}

bool Scene::init() {
    if (program_) return true;
    GLuint vs = compile(gl::VERTEX_SHADER, kVertex);
    GLuint fs = compile(gl::FRAGMENT_SHADER, kFragment);
    if (!vs || !fs) return false;
    program_ = glr.glCreateProgram();
    glr.glAttachShader(program_, vs);
    glr.glAttachShader(program_, fs);
    glr.glLinkProgram(program_);
    glr.glDeleteShader(vs);
    glr.glDeleteShader(fs);
    GLint ok = 0;
    glr.glGetProgramiv(program_, gl::LINK_STATUS, &ok);
    if (!ok) {
        logf("VR scene program failed to link");
        program_ = 0;
        return false;
    }
    u_mvp_ = glr.glGetUniformLocation(program_, "uMvp");
    u_model_ = glr.glGetUniformLocation(program_, "uModel");
    u_mode_ = glr.glGetUniformLocation(program_, "uMode");
    u_color_ = glr.glGetUniformLocation(program_, "uColor");
    u_eye_ = glr.glGetUniformLocation(program_, "uEye");
    u_tex_ = glr.glGetUniformLocation(program_, "uTex");
    u_size_ = glr.glGetUniformLocation(program_, "uSize");
    u_uv_ = glr.glGetUniformLocation(program_, "uUvRect");
    u_light_ = glr.glGetUniformLocation(program_, "uLight");

    const std::vector<Vertex> vertices = build_geometry();
    glr.glGenVertexArrays(1, &vao_);
    glr.glBindVertexArray(vao_);
    glr.glGenBuffers(1, &vbo_);
    glr.glBindBuffer(gl::ARRAY_BUFFER, vbo_);
    glr.glBufferData(gl::ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices.size() * sizeof(Vertex)), vertices.data(),
                     0x88E4 /* STATIC_DRAW */);
    glr.glEnableVertexAttribArray(0);
    glr.glVertexAttribPointer(0, 3, gl::FLOAT, gl::FALSE_, sizeof(Vertex), nullptr);
    glr.glEnableVertexAttribArray(1);
    glr.glVertexAttribPointer(1, 2, gl::FLOAT, gl::FALSE_, sizeof(Vertex), reinterpret_cast<void*>(3 * sizeof(float)));
    glr.glBindVertexArray(0);
    avatar::start_loading();
    return true;
}

// Your character's arms go to the GPU once they've loaded.
bool Scene::upload_arms() {
    const avatar::Model* model = avatar::ready();
    if (arm_vao_ && model == arm_model_) return true;
    if (!model) return false;
    if (arm_vao_) {
        // A new model (you changed your avatar): replace the old one.
        glr.glDeleteVertexArrays(1, &arm_vao_);
        glr.glDeleteBuffers(1, &arm_vbo_);
        glr.glDeleteTextures(1, &arm_texture_);
        arm_vao_ = arm_vbo_ = arm_texture_ = 0;
    }
    arm_model_ = model;
    std::vector<avatar::Vertex> vertices;
    for (int side = 0; side < 2; ++side) {
        arm_first_[side] = static_cast<int>(vertices.size());
        arm_count_[side] = static_cast<int>(model->arms[side].vertices.size());
        arm_hand_[side] = static_cast<int>(model->arms[side].hand_first);
        vertices.insert(vertices.end(), model->arms[side].vertices.begin(), model->arms[side].vertices.end());
    }
    glr.glGenTextures(1, &arm_texture_);
    glr.glBindTexture(gl::TEXTURE_2D, arm_texture_);
    glr.glTexImage2D(gl::TEXTURE_2D, 0, static_cast<GLint>(gl::RGBA8), static_cast<GLsizei>(model->width),
                     static_cast<GLsizei>(model->height), 0, gl::RGBA, gl::UNSIGNED_BYTE, model->rgba.data());
    glr.glTexParameteri(gl::TEXTURE_2D, gl::TEXTURE_MIN_FILTER, static_cast<GLint>(gl::NEAREST));
    glr.glTexParameteri(gl::TEXTURE_2D, gl::TEXTURE_MAG_FILTER, static_cast<GLint>(gl::NEAREST));
    glr.glTexParameteri(gl::TEXTURE_2D, gl::TEXTURE_WRAP_S, static_cast<GLint>(gl::CLAMP_TO_EDGE));
    glr.glTexParameteri(gl::TEXTURE_2D, gl::TEXTURE_WRAP_T, static_cast<GLint>(gl::CLAMP_TO_EDGE));
    glr.glTexParameteri(gl::TEXTURE_2D, gl::TEXTURE_MAX_LEVEL, 0);
    glr.glGenVertexArrays(1, &arm_vao_);
    glr.glBindVertexArray(arm_vao_);
    glr.glGenBuffers(1, &arm_vbo_);
    glr.glBindBuffer(gl::ARRAY_BUFFER, arm_vbo_);
    glr.glBufferData(gl::ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices.size() * sizeof(avatar::Vertex)),
                     vertices.data(), 0x88E4 /* STATIC_DRAW */);
    glr.glEnableVertexAttribArray(0);
    glr.glVertexAttribPointer(0, 3, gl::FLOAT, gl::FALSE_, sizeof(avatar::Vertex), nullptr);
    glr.glEnableVertexAttribArray(1);
    glr.glVertexAttribPointer(1, 2, gl::FLOAT, gl::FALSE_, sizeof(avatar::Vertex),
                              reinterpret_cast<void*>(3 * sizeof(float)));
    glr.glBindVertexArray(vao_);
    logf("Character arms ready: %d and %d triangles", arm_count_[0] / 3, arm_count_[1] / 3);
    return true;
}

void Scene::destroy() {
    if (screen_fbo_) glr.glDeleteFramebuffers(1, &screen_fbo_);
    if (screen_texture_) glr.glDeleteTextures(1, &screen_texture_);
    screen_fbo_ = screen_texture_ = 0;
    width_ = height_ = 0;
    program_ = vao_ = vbo_ = 0;  // freed with the context
    arm_vao_ = arm_vbo_ = arm_texture_ = 0;
    arm_model_ = nullptr;
    items_[0] = items_[1] = ItemBuffers{};
    loose_items_.clear();
    ammo_label_ = reload_label_ = wrist_label_ = Label{};
    loose_labels_.clear();
    hotbar_items_.clear();
    hotbar_back_ = hotbar_front_ = Label{};
    trail_vao_ = trail_vbo_ = 0;
    light_fbo_ = light_texture_ = light_pbo_ = 0;
    light_pending_ = false;
}

void Scene::capture_window(int width, int height, GLuint source_fbo) {
    if (width <= 0 || height <= 0) return;
    if (!screen_fbo_ || width != width_ || height != height_) {
        if (screen_fbo_) glr.glDeleteFramebuffers(1, &screen_fbo_);
        if (screen_texture_) glr.glDeleteTextures(1, &screen_texture_);
        width_ = width;
        height_ = height;
        glr.glGenTextures(1, &screen_texture_);
        glr.glBindTexture(gl::TEXTURE_2D, screen_texture_);
        int levels = 1;
        for (int size = width > height ? width : height; size > 1; size /= 2) ++levels;
        for (int level = 0, w = width, h = height; level < levels; ++level, w = w > 1 ? w / 2 : 1, h = h > 1 ? h / 2 : 1)
            glr.glTexImage2D(gl::TEXTURE_2D, level, static_cast<GLint>(gl::RGBA8), w, h, 0, gl::RGBA, gl::UNSIGNED_BYTE, nullptr);
        glr.glTexParameteri(gl::TEXTURE_2D, gl::TEXTURE_MIN_FILTER, static_cast<GLint>(gl::LINEAR_MIPMAP_LINEAR));
        glr.glTexParameteri(gl::TEXTURE_2D, gl::TEXTURE_MAG_FILTER, static_cast<GLint>(gl::LINEAR));
        glr.glTexParameteri(gl::TEXTURE_2D, gl::TEXTURE_WRAP_S, static_cast<GLint>(gl::CLAMP_TO_EDGE));
        glr.glTexParameteri(gl::TEXTURE_2D, gl::TEXTURE_WRAP_T, static_cast<GLint>(gl::CLAMP_TO_EDGE));
        glr.glTexParameterf(gl::TEXTURE_2D, gl::TEXTURE_MAX_ANISOTROPY, 8.0f);
        while (glr.glGetError() != 0) {
        }
        glr.glGenFramebuffers(1, &screen_fbo_);
        glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, screen_fbo_);
        glr.glFramebufferTexture2D(gl::DRAW_FRAMEBUFFER, gl::COLOR_ATTACHMENT0, gl::TEXTURE_2D, screen_texture_, 0);
        logf("Screen texture %dx%d", width, height);
    }
    glr.glBindFramebuffer(gl::READ_FRAMEBUFFER, source_fbo);
    glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, screen_fbo_);
    glr.glDisable(gl::SCISSOR_TEST);
    glr.glDisable(gl::FRAMEBUFFER_SRGB);
    glr.glBlitFramebuffer(0, 0, width, height, 0, 0, width, height, gl::COLOR_BUFFER_BIT, gl::NEAREST);
    glr.glBindTexture(gl::TEXTURE_2D, screen_texture_);
    glr.glGenerateMipmap(gl::TEXTURE_2D);
}

float Scene::measure_brightness(GLuint fbo, int width, int height) {
    constexpr int kSize = 32;
    if (!fbo || width <= 0 || height <= 0) return -1;
    if (!light_fbo_) {
        glr.glGenTextures(1, &light_texture_);
        glr.glBindTexture(gl::TEXTURE_2D, light_texture_);
        glr.glTexImage2D(gl::TEXTURE_2D, 0, static_cast<GLint>(gl::RGBA8), kSize, kSize, 0, gl::RGBA, gl::UNSIGNED_BYTE,
                         nullptr);
        glr.glTexParameteri(gl::TEXTURE_2D, gl::TEXTURE_MIN_FILTER, static_cast<GLint>(gl::LINEAR));
        glr.glTexParameteri(gl::TEXTURE_2D, gl::TEXTURE_MAX_LEVEL, 0);
        glr.glGenFramebuffers(1, &light_fbo_);
        glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, light_fbo_);
        glr.glFramebufferTexture2D(gl::DRAW_FRAMEBUFFER, gl::COLOR_ATTACHMENT0, gl::TEXTURE_2D, light_texture_, 0);
        glr.glGenBuffers(1, &light_pbo_);
        glr.glBindBuffer(gl::PIXEL_PACK_BUFFER, light_pbo_);
        glr.glBufferData(gl::PIXEL_PACK_BUFFER, kSize * kSize * 4, nullptr, gl::STREAM_READ);
        glr.glBindBuffer(gl::PIXEL_PACK_BUFFER, 0);
    }
    GLint pack = 0;
    glr.glGetIntegerv(gl::PIXEL_PACK_BUFFER_BINDING, &pack);
    glr.glBindBuffer(gl::PIXEL_PACK_BUFFER, light_pbo_);
    float brightness = -1;
    // Read a few frames after it was copied: any sooner and the GPU may not
    // have got to it yet, and reading would wait for it.
    if (light_pending_ && ++light_age_ < 4) {
        glr.glBindBuffer(gl::PIXEL_PACK_BUFFER, static_cast<GLuint>(pack));
        return brightness;
    }
    if (light_pending_) {
        static uint8_t pixels[kSize * kSize * 4];
        glr.glGetBufferSubData(gl::PIXEL_PACK_BUFFER, 0, sizeof(pixels), pixels);
        double sum = 0;
        for (int i = 0; i < kSize * kSize; ++i)
            sum += 0.2126 * pixels[i * 4] + 0.7152 * pixels[i * 4 + 1] + 0.0722 * pixels[i * 4 + 2];
        brightness = static_cast<float>(sum / (kSize * kSize * 255.0));
    }
    // The middle of the view, where you're looking, shrunk down for next frame.
    glr.glBindFramebuffer(gl::READ_FRAMEBUFFER, fbo);
    glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, light_fbo_);
    glr.glDisable(gl::SCISSOR_TEST);
    glr.glBlitFramebuffer(width / 5, height / 5, width - width / 5, height - height / 5, 0, 0, kSize, kSize,
                          gl::COLOR_BUFFER_BIT, gl::LINEAR);
    glr.glBindFramebuffer(gl::READ_FRAMEBUFFER, light_fbo_);
    glr.glPixelStorei(0x0D05 /* PACK_ALIGNMENT */, 4);
    glr.glReadPixels(0, 0, kSize, kSize, gl::RGBA, gl::UNSIGNED_BYTE, nullptr);
    light_pending_ = true;
    light_age_ = 0;
    glr.glBindBuffer(gl::PIXEL_PACK_BUFFER, static_cast<GLuint>(pack));
    return brightness;
}

void Scene::draw(int first, int count, const Mat4& view_projection, const Mat4& model, int mode, const float color[4]) {
    const Mat4 mvp = view_projection * model;
    glr.glUniformMatrix4fv(u_mvp_, 1, gl::FALSE_, mvp.m);
    glr.glUniformMatrix4fv(u_model_, 1, gl::FALSE_, model.m);
    glr.glUniform1i(u_mode_, mode);
    if (color) glr.glUniform4f(u_color_, color[0], color[1], color[2], color[3]);
    glr.glDrawArrays(gl::TRIANGLES, first, count);
}

// Fills the bound texture. Hytale may have left its own row settings for uploads.
static void upload_rgba(int width, int height, const uint8_t* rgba) {
    GLint alignment = 4, row = 0, unpack = 0;
    glr.glGetIntegerv(gl::UNPACK_ALIGNMENT, &alignment);
    glr.glGetIntegerv(gl::UNPACK_ROW_LENGTH, &row);
    glr.glGetIntegerv(gl::PIXEL_UNPACK_BUFFER_BINDING, &unpack);
    glr.glPixelStorei(gl::UNPACK_ALIGNMENT, 4);
    glr.glPixelStorei(gl::UNPACK_ROW_LENGTH, 0);
    glr.glBindBuffer(gl::PIXEL_UNPACK_BUFFER, 0);
    glr.glTexImage2D(gl::TEXTURE_2D, 0, static_cast<GLint>(gl::RGBA8), width, height, 0, gl::RGBA, gl::UNSIGNED_BYTE,
                     rgba);
    glr.glPixelStorei(gl::UNPACK_ALIGNMENT, alignment);
    glr.glPixelStorei(gl::UNPACK_ROW_LENGTH, row);
    glr.glBindBuffer(gl::PIXEL_UNPACK_BUFFER, static_cast<GLuint>(unpack));
}

// The item in a hand, from its own model. Its mesh is sent again only when
// it moved (a bow being drawn), once for both eyes.
void Scene::draw_item(ItemBuffers& b, const ItemView& item, float light, const Mat4& vp) {
    if (!item.shown || !item.mesh || item.mesh->empty() || !item.rgba) return;
    GLint texture = 0;
    glr.glGetIntegerv(gl::TEXTURE_BINDING_2D, &texture);
    if (!b.vao) {
        glr.glGenVertexArrays(1, &b.vao);
        glr.glGenBuffers(1, &b.vbo);
        glr.glGenTextures(1, &b.texture);
        glr.glBindVertexArray(b.vao);
        glr.glBindBuffer(gl::ARRAY_BUFFER, b.vbo);
        glr.glEnableVertexAttribArray(0);
        glr.glVertexAttribPointer(0, 3, gl::FLOAT, gl::FALSE_, sizeof(blocky::Vertex), nullptr);
        glr.glEnableVertexAttribArray(1);
        glr.glVertexAttribPointer(1, 2, gl::FLOAT, gl::FALSE_, sizeof(blocky::Vertex),
                                  reinterpret_cast<void*>(3 * sizeof(float)));
    }
    glr.glBindVertexArray(b.vao);
    glr.glBindTexture(gl::TEXTURE_2D, b.texture);
    if (b.image != item.texture_serial) {
        b.image = item.texture_serial;
        upload_rgba(item.width, item.height, item.rgba);
        glr.glTexParameteri(gl::TEXTURE_2D, gl::TEXTURE_MIN_FILTER, static_cast<GLint>(gl::NEAREST));
        glr.glTexParameteri(gl::TEXTURE_2D, gl::TEXTURE_MAG_FILTER, static_cast<GLint>(gl::NEAREST));
        glr.glTexParameteri(gl::TEXTURE_2D, gl::TEXTURE_WRAP_S, static_cast<GLint>(gl::CLAMP_TO_EDGE));
        glr.glTexParameteri(gl::TEXTURE_2D, gl::TEXTURE_WRAP_T, static_cast<GLint>(gl::CLAMP_TO_EDGE));
        glr.glTexParameteri(gl::TEXTURE_2D, gl::TEXTURE_MAX_LEVEL, 0);
    }
    if (b.mesh != item.mesh_serial) {
        b.mesh = item.mesh_serial;
        b.count = static_cast<int>(item.mesh->size());
        glr.glBindBuffer(gl::ARRAY_BUFFER, b.vbo);
        glr.glBufferData(gl::ARRAY_BUFFER, static_cast<GLsizeiptr>(item.mesh->size() * sizeof(blocky::Vertex)),
                         item.mesh->data(), 0x88E0 /* STREAM_DRAW */);
    }
    glr.glUniform1f(u_light_, light);
    draw(0, b.count, vp, item.model, 8, nullptr);
    glr.glBindVertexArray(vao_);
    glr.glBindTexture(gl::TEXTURE_2D, static_cast<GLuint>(texture));
}

// The streaks behind swung blades, in the depth the hands are in.
void Scene::draw_trails(const Mat4& vp, const SceneView& scene) {
    if (scene.trails[0].empty() && scene.trails[1].empty() && scene.strike.empty()) return;
    if (!trail_vao_) {
        glr.glGenVertexArrays(1, &trail_vao_);
        glr.glGenBuffers(1, &trail_vbo_);
        glr.glBindVertexArray(trail_vao_);
        glr.glBindBuffer(gl::ARRAY_BUFFER, trail_vbo_);
        glr.glEnableVertexAttribArray(0);
        glr.glVertexAttribPointer(0, 3, gl::FLOAT, gl::FALSE_, sizeof(TrailVertex), nullptr);
        glr.glEnableVertexAttribArray(1);
        glr.glVertexAttribPointer(1, 2, gl::FLOAT, gl::FALSE_, sizeof(TrailVertex),
                                  reinterpret_cast<void*>(3 * sizeof(float)));
    }
    glr.glBindVertexArray(trail_vao_);
    glr.glBindBuffer(gl::ARRAY_BUFFER, trail_vbo_);
    glr.glEnable(gl::DEPTH_TEST);
    glr.glDepthMask(0);
    glr.glEnable(gl::BLEND);
    glr.glBlendFuncSeparate(gl::SRC_ALPHA, gl::ONE_MINUS_SRC_ALPHA, gl::ONE, gl::ONE_MINUS_SRC_ALPHA);
    glr.glUniform1f(u_light_, scene.light);
    const float white[4] = {1.0f, 1.0f, 1.0f, 0.65f};
    for (const std::vector<TrailVertex>* trail : {&scene.trails[0], &scene.trails[1], &scene.strike}) {
        if (trail->empty()) continue;
        glr.glBufferData(gl::ARRAY_BUFFER, static_cast<GLsizeiptr>(trail->size() * sizeof(TrailVertex)), trail->data(),
                         0x88E0 /* STREAM_DRAW */);
        draw(0, static_cast<int>(trail->size()), vp, Mat4{}, 9, white);
    }
    glr.glDepthMask(1);
    glr.glBindVertexArray(vao_);
}

// One quad. Its picture is only sent when it changed.
void Scene::draw_label(Label& label, const Mat4& vp, const Mat4& model, const AmmoPicture* picture, uint64_t serial) {
    if (!picture || picture->rgba.empty()) return;
    const bool made = label.texture != 0;
    if (!made) glr.glGenTextures(1, &label.texture);
    glr.glBindTexture(gl::TEXTURE_2D, label.texture);
    if (!made) {
        glr.glTexParameteri(gl::TEXTURE_2D, gl::TEXTURE_MIN_FILTER, static_cast<GLint>(gl::LINEAR_MIPMAP_LINEAR));
        glr.glTexParameteri(gl::TEXTURE_2D, gl::TEXTURE_MAG_FILTER, static_cast<GLint>(gl::LINEAR));
        glr.glTexParameteri(gl::TEXTURE_2D, gl::TEXTURE_WRAP_S, static_cast<GLint>(gl::CLAMP_TO_EDGE));
        glr.glTexParameteri(gl::TEXTURE_2D, gl::TEXTURE_WRAP_T, static_cast<GLint>(gl::CLAMP_TO_EDGE));
    }
    if (label.image != serial) {
        label.image = serial;
        upload_rgba(picture->width, picture->height, picture->rgba.data());
        glr.glGenerateMipmap(gl::TEXTURE_2D);
    }
    // On top of the weapon it belongs to, wherever that's turned.
    glr.glDisable(gl::DEPTH_TEST);
    glr.glEnable(gl::BLEND);
    glr.glBlendFuncSeparate(gl::ONE, gl::ONE_MINUS_SRC_ALPHA, gl::ONE, gl::ONE_MINUS_SRC_ALPHA);
    draw(kQuadFirst, kQuadCount, vp, model, 6, nullptr);
}

void Scene::draw_hands(const Mat4& vp, const SceneView& scene, bool in_world) {
    const Screen& s = scene.screen;
    const Mat4 screen_frame = s.frame();
    glr.glEnable(gl::DEPTH_TEST);
    glr.glDepthMask(1);
    glr.glEnable(gl::BLEND);
    glr.glBlendFuncSeparate(gl::SRC_ALPHA, gl::ONE_MINUS_SRC_ALPHA, gl::ONE, gl::ONE_MINUS_SRC_ALPHA);
    if (loose_items_.size() < scene.loose.size()) loose_items_.resize(scene.loose.size());
    for (size_t i = 0; i < scene.loose.size(); ++i)
        draw_item(loose_items_[i], scene.loose[i].view, scene.light * scene.loose[i].light, vp);
    for (int side = 0; side < 2; ++side) {
        const HandView& hand = scene.hands[side];
        if (!hand.valid) continue;
        draw_item(items_[side], scene.items[side], scene.light, vp);
        const Mat4 palm = hand.placed ? hand.palm : hand.pose * translation(kPalm);
        // Lit up when it can take hold of a handle, brighter while it does.
        const float glow = 1.0f + 0.9f * hand.glow;
        glr.glUniform1f(u_light_, scene.light * glow);
        if (scene.character_arms && upload_arms() && arm_count_[side] > 0) {
            // Your character's forearm and hand, palm on the grip, arm back along the controller.
            GLint texture = 0;
            glr.glGetIntegerv(gl::TEXTURE_BINDING_2D, &texture);
            glr.glBindTexture(gl::TEXTURE_2D, arm_texture_);
            glr.glBindVertexArray(arm_vao_);
            const float k = scene.arm_scale;
            const Mat4 size = hvr::scale({k, k, k});
            draw(arm_first_[side], arm_hand_[side], vp, palm * size, 8, nullptr);
            draw(arm_first_[side] + arm_hand_[side], arm_count_[side] - arm_hand_[side], vp,
                 (hand.placed ? palm * hand.fist : palm) * size, 8, nullptr);
            glr.glBindVertexArray(vao_);
            glr.glBindTexture(gl::TEXTURE_2D, static_cast<GLuint>(texture));
        } else {
            // A blocky hand in Hytale's style, closed around where a held item
            // sits: fist, thumb and sleeve cuff, around the palm.
            const float l = scene.light * glow;
            const float skin[4] = {0.87f * l, 0.67f * l, 0.53f * l, 1.0f};
            const float thumb_skin[4] = {0.80f * l, 0.60f * l, 0.47f * l, 1.0f};
            const float sleeve[4] = {0.30f * l, 0.33f * l, 0.42f * l, 1.0f};
            const float mirror = side == 0 ? -1.0f : 1.0f;
            draw(kCubeFirst, kCubeCount, vp, palm * translation({0, -0.005f, 0}) * hvr::scale({0.075f, 0.085f, 0.085f}), 1,
                 skin);
            draw(kCubeFirst, kCubeCount, vp,
                 palm * translation({-0.042f * mirror, 0.02f, -0.02f}) * hvr::scale({0.022f, 0.03f, 0.045f}), 1, thumb_skin);
            draw(kCubeFirst, kCubeCount, vp, palm * translation({0, -0.005f, 0.07f}) * hvr::scale({0.07f, 0.08f, 0.06f}), 1,
                 sleeve);
        }
        if (!hand.laser) continue;
        const Vec3 origin = position_of(hand.pose);
        const Vec3 forward = normalize(transform_direction(hand.pose, {0, 0, -1}));
        const float length = hand.laser_length;
        const float beam[4] = {hand.hovering ? 1.0f : 0.75f, hand.hovering ? 0.78f : 0.82f, hand.hovering ? 0.3f : 0.95f,
                               hand.hovering ? 0.85f : 0.45f};
        const Mat4 line = aim(origin + forward * (length * 0.5f), forward) * hvr::scale({0.003f, 0.003f, length});
        if (in_world) {
            // Faint through blocks, so you can always see where you point.
            const float through[4] = {beam[0], beam[1], beam[2], beam[3] * 0.5f};
            glr.glDepthMask(0);
            glr.glDisable(gl::DEPTH_TEST);
            draw(kCubeFirst, kCubeCount, vp, line, 1, through);
            glr.glEnable(gl::DEPTH_TEST);
            glr.glDepthMask(1);
        }
        draw(kCubeFirst, kCubeCount, vp, line, 1, beam);
    }
    const std::pair<float, const Mat4*> areas[] = {{scene.grip_area, &scene.grip_area_model},
                                                   {scene.reload_area, &scene.reload_area_model}};
    for (const auto& [strength, model] : areas) {
        if (strength <= 0.01f) continue;
        // Faint through whatever covers it, so a wide blade can't hide it, and
        // stronger where it's in plain view.
        const float shown = std::clamp(strength, 0.0f, 1.0f);
        const float through[4] = {1.0f, 0.82f, 0.15f, 0.15f * shown};
        const float plain[4] = {1.0f, 0.82f, 0.15f, 0.4f * shown};
        glr.glDepthMask(0);
        glr.glDisable(gl::DEPTH_TEST);
        draw(kCubeFirst, kCubeCount, vp, *model, 1, through);
        glr.glEnable(gl::DEPTH_TEST);
        draw(kCubeFirst, kCubeCount, vp, *model, 1, plain);
        glr.glDepthMask(1);
    }
    if (scene.target && scene.hands[scene.target_hand].valid) {
        // A faint line from the hand (or barrel) to what you'll interact with, and a mark on it.
        const Vec3 origin = scene.target_from;
        const Vec3 to = scene.target_point - origin;
        const float length = hvr::length(to);
        if (length > 0.05f) {
            const Vec3 forward = to * (1.0f / length);
            const float beam[4] = {0.95f, 0.95f, 1.0f, 0.28f};
            const float mark[4] = {1.0f, 1.0f, 1.0f, 0.75f};
            glr.glDepthMask(0);
            draw(kCubeFirst, kCubeCount, vp,
                 aim(origin + forward * (length * 0.5f), forward) * hvr::scale({0.002f, 0.002f, length}), 1, beam);
            const float size = std::clamp(length * 0.012f, 0.006f, 0.04f);
            // The mark sits on what it marks, so it isn't tested against it.
            glr.glDisable(gl::DEPTH_TEST);
            draw(kCubeFirst, kCubeCount, vp, aim(scene.target_point - forward * 0.01f, forward) * hvr::scale({size, size, size}),
                 1, mark);
            glr.glEnable(gl::DEPTH_TEST);
            glr.glDepthMask(1);
        }
    }
    if (scene.arc) {
        // Green with a ring where you'd land, dim red where you can't.
        const float good[4] = {0.45f, 1.0f, 0.4f, 0.85f}, bad[4] = {0.9f, 0.2f, 0.15f, 0.4f};
        const float* color = scene.arc_lands ? good : bad;
        glr.glDepthMask(0);
        for (const Vec3& dot : scene.arc_dots) {
            const float size = std::clamp(hvr::length(dot - scene.eye) * 0.01f, 0.006f, 0.05f);
            draw(kCubeFirst, kCubeCount, vp, translation(dot) * hvr::scale({size, size, size}), 1, color);
        }
        if (scene.arc_lands) {
            constexpr int kSides = 12;
            const float angle = 2 * 3.14159265f / kSides, r = scene.arc_ring;
            const float side = 2 * r * std::tan(angle / 2);
            for (int i = 0; i < kSides; ++i)
                draw(kCubeFirst, kCubeCount, vp,
                     translation(scene.arc_landing) * rotation_y(angle * static_cast<float>(i)) *
                         translation({r, 0.02f, 0}) * hvr::scale({0.03f, 0.02f, side}),
                     1, good);
        }
        glr.glDepthMask(1);
    }
    if (scene.dot) {
        const float dot_color[4] = {1.0f, 0.82f, 0.35f, 1.0f};
        const Vec3 local{(scene.dot_u - 0.5f) * s.width, (0.5f - scene.dot_v) * s.height, 0.004f};
        const float size = s.posed ? 0.012f : 0.03f;
        glr.glDisable(gl::DEPTH_TEST);
        draw(kQuadFirst, kQuadCount, vp, screen_frame * translation(local) * hvr::scale({size, size, 1}), 5, dot_color);
    }
}

namespace {

// The format of the depth image attached to the framebuffer bound at target.
GLenum depth_format(GLenum target) {
    GLint type = 0, name = 0, format = 0;
    glr.glGetFramebufferAttachmentParameteriv(target, gl::DEPTH_ATTACHMENT, gl::FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &type);
    if (!type) return 0;
    glr.glGetFramebufferAttachmentParameteriv(target, gl::DEPTH_ATTACHMENT, gl::FRAMEBUFFER_ATTACHMENT_OBJECT_NAME, &name);
    if (type == static_cast<GLint>(gl::TEXTURE)) {
        GLint bound = 0;
        glr.glGetIntegerv(gl::TEXTURE_BINDING_2D, &bound);
        glr.glBindTexture(gl::TEXTURE_2D, static_cast<GLuint>(name));
        glr.glGetTexLevelParameteriv(gl::TEXTURE_2D, 0, gl::TEXTURE_INTERNAL_FORMAT, &format);
        glr.glBindTexture(gl::TEXTURE_2D, static_cast<GLuint>(bound));
    } else if (glr.glGetNamedRenderbufferParameteriv) {
        glr.glGetNamedRenderbufferParameteriv(static_cast<GLuint>(name), gl::RENDERBUFFER_INTERNAL_FORMAT, &format);
    }
    return static_cast<GLenum>(format);
}

// Depth only copies between images of the same format, and which one Hytale
// uses is up to Hytale. Gives the framebuffer being drawn to a depth image like
// the one being read, in place of its own. Returns whether that changed it.
bool match_depth(int width, int height) {
    const GLenum theirs = depth_format(gl::READ_FRAMEBUFFER), ours = depth_format(gl::DRAW_FRAMEBUFFER);
    GLint type = 0, name = 0;
    glr.glGetFramebufferAttachmentParameteriv(gl::DRAW_FRAMEBUFFER, gl::DEPTH_ATTACHMENT,
                                              gl::FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &type);
    if (!theirs || theirs == ours || type != static_cast<GLint>(gl::RENDERBUFFER)) {
        logf("Hands: Hytale's depth is 0x%x, ours 0x%x", theirs, ours);
        return false;
    }
    glr.glGetFramebufferAttachmentParameteriv(gl::DRAW_FRAMEBUFFER, gl::DEPTH_ATTACHMENT,
                                              gl::FRAMEBUFFER_ATTACHMENT_OBJECT_NAME, &name);
    const GLuint buffer = static_cast<GLuint>(name);
    const bool stencil = theirs == gl::DEPTH24_STENCIL8 || theirs == 0x8CAD /* DEPTH32F_STENCIL8 */;
    glr.glFramebufferRenderbuffer(gl::DRAW_FRAMEBUFFER, gl::DEPTH_STENCIL_ATTACHMENT, gl::RENDERBUFFER, 0);
    glr.glBindRenderbuffer(gl::RENDERBUFFER, buffer);
    glr.glRenderbufferStorage(gl::RENDERBUFFER, theirs, width, height);
    glr.glFramebufferRenderbuffer(gl::DRAW_FRAMEBUFFER, stencil ? gl::DEPTH_STENCIL_ATTACHMENT : gl::DEPTH_ATTACHMENT,
                                  gl::RENDERBUFFER, buffer);
    const bool complete = glr.glCheckFramebufferStatus(gl::DRAW_FRAMEBUFFER) == gl::FRAMEBUFFER_COMPLETE;
    static int logged = 0;
    if (logged++ < 2) logf("Hands: using Hytale's depth format 0x%x in place of 0x%x%s", theirs, ours, complete ? "" : ", but it doesn't fit");
    glr.glGetError();
    return complete;
}

}  // namespace

void Scene::render_overlay(GLuint fbo, int width, int height, const Mat4& projection, const Mat4& view,
                           const SceneView& scene, GLuint hud_texture, const HandDepth* depth) {
    if (!program_ || !fbo) return;
    glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, fbo);
    glr.glViewport(0, 0, width, height);
    glr.glDisable(gl::SCISSOR_TEST);
    glr.glDisable(gl::STENCIL_TEST);
    glr.glDisable(gl::CULL_FACE);
    glr.glDisable(gl::FRAMEBUFFER_SRGB);
    glr.glColorMask(1, 1, 1, 1);
    glr.glDepthMask(1);
    glr.glClear(gl::DEPTH_BUFFER_BIT);
    glr.glUseProgram(program_);
    glr.glBindVertexArray(vao_);
    glr.glActiveTexture(gl::TEXTURE0);
    glr.glBindSampler(0, 0);
    glr.glUniform1i(u_tex_, 0);
    glr.glUniform4f(u_uv_, 0, 0, 1, 1);
    glr.glUniform4f(u_color_, 1, 1, 1, 1);
    glr.glUniform3f(u_eye_, scene.eye.x, scene.eye.y, scene.eye.z);
    glr.glBlendEquation(gl::FUNC_ADD);
    const Mat4 vp = projection * view;
    if (scene.blackout > 0.001f) {
        // Before the HUD, so the menu that turns this off stays readable.
        glr.glDisable(gl::DEPTH_TEST);
        glr.glEnable(gl::BLEND);
        glr.glBlendFuncSeparate(gl::SRC_ALPHA, gl::ONE_MINUS_SRC_ALPHA, gl::ONE, gl::ONE_MINUS_SRC_ALPHA);
        const Mat4 clip = hvr::scale({4, 4, 1});
        glr.glUniformMatrix4fv(u_mvp_, 1, gl::FALSE_, clip.m);
        glr.glUniformMatrix4fv(u_model_, 1, gl::FALSE_, clip.m);
        glr.glUniform1i(u_mode_, 7);
        // A lens shut past its middle: the same black everywhere.
        glr.glUniform4f(u_color_, -1.0f, 1.0f, 0, scene.blackout);
        glr.glDrawArrays(gl::TRIANGLES, kQuadFirst, kQuadCount);
        glr.glUniform4f(u_color_, 1, 1, 1, 1);
    }
    if (hud_texture) {
        glr.glBindTexture(gl::TEXTURE_2D, hud_texture);
        glr.glDisable(gl::DEPTH_TEST);
        glr.glDepthMask(0);
        glr.glEnable(gl::BLEND);
        glr.glBlendFuncSeparate(gl::ONE, gl::ONE_MINUS_SRC_ALPHA, gl::ONE, gl::ONE_MINUS_SRC_ALPHA);
        bool front = true;
        if (scene.sheet) {
            // Paper with a darker rim, and from behind nothing else.
            const Screen& s = scene.screen;
            const float l = std::max(scene.light, 0.35f);
            const float rim[4] = {0.30f * l, 0.20f * l, 0.11f * l, 1.0f}, paper[4] = {0.72f * l, 0.60f * l, 0.42f * l, 1.0f};
            const AmmoPicture* hints = scene.sheet_hints;
            const float top = hints && hints->width ? s.width * static_cast<float>(hints->height) / static_cast<float>(hints->width) : 0;
            const auto layer = [&](float past, const float* color) {
                draw(kQuadFirst, kQuadCount, vp,
                     s.frame() * translation({0, top * 0.5f, 0}) *
                         hvr::scale({s.width + 2 * past, s.height + top + 2 * past, 1}), 1, color);
            };
            layer(0.016f, rim);
            layer(0.012f, paper);
            front = transform_point(inverse_rigid(s.frame()), scene.eye).z > 0;
            if (front && top > 0) {
                draw_label(sheet_label_, vp, s.frame() * translation({0, (s.height + top) * 0.5f, 0}) * hvr::scale({s.width, top, 1}),
                           hints, scene.sheet_hints_serial);
                glr.glBindTexture(gl::TEXTURE_2D, hud_texture);
            }
            glr.glUniform4f(u_color_, 1, 1, 1, 1);
        }
        if (front && scene.hud_cut) {
            // The HUD around that piece: under it, over it and to its sides.
            const float* r = scene.hud_cut_uv;
            const float right = r[0] + r[2], top = r[1] + r[3];
            for (const auto& [u0, v0, u1, v1] : {std::array{0.0f, 0.0f, 1.0f, r[1]}, std::array{0.0f, top, 1.0f, 1.0f},
                                                 std::array{0.0f, r[1], r[0], top}, std::array{right, r[1], 1.0f, top}}) {
                if (u1 <= u0 || v1 <= v0) continue;
                glr.glUniform4f(u_uv_, u0, v0, u1 - u0, v1 - v0);
                draw(kQuadFirst, kQuadCount, vp, scene.screen.model() *
                     translation({(u0 + u1) * 0.5f - 0.5f, (v0 + v1) * 0.5f - 0.5f, 0}) * hvr::scale({u1 - u0, v1 - v0, 1}),
                     6, nullptr);
            }
            glr.glUniform4f(u_uv_, 0, 0, 1, 1);
        } else if (front) {
            draw(kQuadFirst, kQuadCount, vp, scene.screen.model(), 6, nullptr);
        }
        if (scene.hotbar) {
            const float* r = scene.hotbar_uv;
            glr.glUniform4f(u_uv_, r[0], r[1], r[2], r[3]);
            draw(kQuadFirst, kQuadCount, vp, scene.hotbar_model, 6, nullptr);
            glr.glUniform4f(u_uv_, 0, 0, 1, 1);
        }
    }
    if (scene.own_hotbar.shown && scene.scope < 0.5f) {
        const SceneView::Hotbar& bar = scene.own_hotbar;
        draw_label(hotbar_back_, vp, bar.model, bar.back, bar.back_serial);
        GLint func = 0;
        glr.glGetIntegerv(gl::DEPTH_FUNC, &func);
        glr.glDepthFunc(gl::LEQUAL);
        glr.glEnable(gl::DEPTH_TEST);
        glr.glDepthMask(1);
        if (hotbar_items_.size() < bar.items.size()) hotbar_items_.resize(bar.items.size());
        for (size_t i = 0; i < bar.items.size(); ++i) draw_item(hotbar_items_[i], bar.items[i].view, bar.items[i].light, vp);
        draw_label(hotbar_front_, vp, bar.model, bar.front, bar.front_serial);
        glr.glDepthFunc(static_cast<GLenum>(func));
        // Your hands go over it.
        glr.glClear(gl::DEPTH_BUFFER_BIT);
    }
    // In Hytale's own depth, so blocks, the held item and your hands cover each
    // other properly; else on top of everything.
    bool shared = false;
    if (depth && depth->fbo && depth_ok_) {
        for (int i = 0; i < 8 && glr.glGetError() != 0; ++i) {
        }
        glr.glBindFramebuffer(gl::READ_FRAMEBUFFER, depth->fbo);
        glr.glBlitFramebuffer(0, 0, depth->width, depth->height, 0, 0, width, height, gl::DEPTH_BUFFER_BIT, gl::NEAREST);
        GLenum error = glr.glGetError();
        if (error && match_depth(width, height)) {
            glr.glBlitFramebuffer(0, 0, depth->width, depth->height, 0, 0, width, height, gl::DEPTH_BUFFER_BIT, gl::NEAREST);
            error = glr.glGetError();
        }
        glr.glBindFramebuffer(gl::READ_FRAMEBUFFER, fbo);
        if (error) {
            depth_ok_ = false;
            logf("Hands: couldn't copy Hytale's depth (GL error 0x%x, %dx%d to %dx%d); hands stay on top", error,
                 depth->width, depth->height, width, height);
            glr.glDepthMask(1);
            glr.glClear(gl::DEPTH_BUFFER_BIT);
        } else {
            shared = true;
        }
    }
    GLint old_func = 0;
    if (shared) {
        glr.glGetIntegerv(gl::DEPTH_FUNC, &old_func);
        glr.glDepthFunc(static_cast<GLenum>(depth->depth_func));
    }
    if (scene.scope < 0.5f) {
        draw_hands(shared ? depth->view_projection : vp, scene, shared);
        draw_trails(shared ? depth->view_projection : vp, scene);
        const Mat4& labels = shared ? depth->view_projection : vp;
        if (loose_labels_.size() < scene.loose_labels.size()) loose_labels_.resize(scene.loose_labels.size());
        for (size_t i = 0; i < scene.loose_labels.size(); ++i) {
            const LooseLabel& l = scene.loose_labels[i];
            draw_label(loose_labels_[i], labels, l.model, l.picture, l.serial);
        }
        if (scene.ammo) draw_label(ammo_label_, labels, scene.ammo_model, scene.ammo_picture, scene.ammo_serial);
        if (scene.wrist) draw_label(wrist_label_, labels, scene.wrist_model, scene.wrist_picture, scene.wrist_serial);
        if (scene.reload_label) draw_label(reload_label_, labels, scene.reload_label_model, scene.reload_picture, 1);
    }
    if (shared) glr.glDepthFunc(static_cast<GLenum>(old_func));
    if (scene.vignette > 0.01f || scene.scope > 0.01f) {
        // Centered on straight ahead, which isn't the middle of an off-center eye image.
        const float cx = -projection.at(0, 2), cy = -projection.at(1, 2);
        glr.glDisable(gl::DEPTH_TEST);
        glr.glEnable(gl::BLEND);
        glr.glBlendFuncSeparate(gl::SRC_ALPHA, gl::ONE_MINUS_SRC_ALPHA, gl::ONE, gl::ONE_MINUS_SRC_ALPHA);
        // Through a spyglass the lens closes in from the edges as it's raised.
        const bool scope = scene.scope > 0.01f;
        const float color[4] = {scope ? 0.55f + 1.6f * (1 - scene.scope) : 0, scope ? 1.0f : 0, 0,
                                scope ? 1.0f : scene.vignette};
        const Mat4 clip = hvr::scale({4, 4, 1});
        glr.glUniformMatrix4fv(u_mvp_, 1, gl::FALSE_, clip.m);
        const Mat4 offset = translation({-cx, -cy, 0}) * clip;
        glr.glUniformMatrix4fv(u_model_, 1, gl::FALSE_, offset.m);
        glr.glUniform1i(u_mode_, 7);
        glr.glUniform4f(u_color_, color[0], color[1], color[2], color[3]);
        glr.glDrawArrays(gl::TRIANGLES, kQuadFirst, kQuadCount);
    }
    glr.glBindVertexArray(0);
}

void Scene::render(const EyeTarget& target, const Mat4& projection, const Mat4& view, const SceneView& scene) {
    if (!program_) return;
    glr.glBindFramebuffer(gl::DRAW_FRAMEBUFFER, target.fbo());
    glr.glViewport(0, 0, target.width(), target.height());
    glr.glDisable(gl::SCISSOR_TEST);
    glr.glDisable(gl::STENCIL_TEST);
    glr.glDisable(gl::CULL_FACE);
    glr.glDisable(gl::FRAMEBUFFER_SRGB);
    glr.glColorMask(1, 1, 1, 1);
    glr.glDepthMask(1);
    glr.glClearColor(0.01f, 0.012f, 0.018f, 1.0f);
    glr.glClear(gl::COLOR_BUFFER_BIT | gl::DEPTH_BUFFER_BIT);
    glr.glUseProgram(program_);
    glr.glBindVertexArray(vao_);
    glr.glActiveTexture(gl::TEXTURE0);
    glr.glBindSampler(0, 0);
    glr.glBindTexture(gl::TEXTURE_2D, screen_texture_);
    glr.glUniform1i(u_tex_, 0);
    glr.glUniform4f(u_uv_, 0, 0, 1, 1);
    glr.glUniform4f(u_color_, 1, 1, 1, 1);
    glr.glBlendEquation(gl::FUNC_ADD);
    glr.glBlendFuncSeparate(gl::SRC_ALPHA, gl::ONE_MINUS_SRC_ALPHA, gl::ONE, gl::ONE_MINUS_SRC_ALPHA);
    glr.glUniform3f(u_eye_, scene.eye.x, scene.eye.y, scene.eye.z);
    const Mat4 vp = projection * view;

    // Sky
    glr.glDisable(gl::DEPTH_TEST);
    glr.glDepthMask(0);
    glr.glDisable(gl::BLEND);
    draw(kCubeFirst, kCubeCount, vp, translation(scene.eye) * hvr::scale({80, 80, 80}), 3, nullptr);

    // Floor
    glr.glEnable(gl::DEPTH_TEST);
    glr.glDepthMask(1);
    glr.glEnable(gl::BLEND);
    if (scene.floor) draw(kFloorFirst, kFloorCount, vp, Mat4{}, 2, nullptr);

    // Screen glow, then the screen itself.
    const Screen& s = scene.screen;
    const Mat4 screen_frame = s.frame();
    const float glow[4] = {0.55f, 0.62f, 0.75f, 1.0f};
    glr.glDepthMask(0);
    glr.glUniform4f(u_color_, glow[0], glow[1], glow[2], glow[3]);
    {
        const float w = s.width * 1.25f, h = s.height * 1.25f;
        glr.glUniform2f(u_size_, w, h);
        draw(kQuadFirst, kQuadCount, vp, screen_frame * translation({0, 0, -0.02f}) * hvr::scale({w, h, 1}), 4, glow);
    }
    glr.glDepthMask(1);
    glr.glUniform2f(u_size_, s.width, s.height);
    draw(kQuadFirst, kQuadCount, vp, s.model(), 0, nullptr);

    draw_hands(vp, scene);
    glr.glBindVertexArray(0);
}

}  // namespace hvr
