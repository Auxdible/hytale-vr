#include "eye_shot.h"

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

#include "asset_files.h"
#include "internal.h"
#include "log.h"
#include "stereo.h"

namespace hvr::eye_shot {
namespace {

std::atomic<bool> g_requested{false};
std::atomic<bool> g_saving{false};

struct Copy {
    std::wstring path;
    int width = 0, height = 0;
    bool opaque = false;  // the eyes' alpha means nothing; the shading buffer's is the shadow
    GLuint buffer = 0;
};
std::vector<Copy> g_copies;
int g_age = 0;

void copy(GLuint fbo, int width, int height, bool opaque, const std::wstring& path) {
    Copy c{path, width, height, opaque, 0};
    glr.glGenBuffers(1, &c.buffer);
    glr.glBindBuffer(gl::PIXEL_PACK_BUFFER, c.buffer);
    glr.glBufferData(gl::PIXEL_PACK_BUFFER, static_cast<GLsizeiptr>(width) * height * 4, nullptr, gl::STREAM_READ);
    glr.glBindFramebuffer(gl::READ_FRAMEBUFFER, fbo);
    glr.glReadPixels(0, 0, width, height, gl::RGBA, gl::UNSIGNED_BYTE, nullptr);
    g_copies.push_back(std::move(c));
}

void write_matrix(FILE* file, const char* name, int eye, const Mat4& m) {
    std::fprintf(file, "%s %d", name, eye);
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) std::fprintf(file, " %.7g", m.at(r, c));
    std::fprintf(file, "\n");
}

void start(const GLuint eye_fbo[2], int width, int height, const std::wstring& name) {
    static const wchar_t* const sides[2] = {L"_left", L"_right"};
    const std::wstring base = log_dir() + L"\\" + name;
    const stereo::EyeReport report = stereo::eye_report();
    glr.glPixelStorei(0x0D05 /* PACK_ALIGNMENT */, 4);
    for (int eye = 0; eye < 2; ++eye) copy(eye_fbo[eye], width, height, true, base + sides[eye] + L".png");
    if (report.shading[0] && report.shading[1]) {
        GLuint fbo = 0;
        glr.glGenFramebuffers(1, &fbo);
        for (int eye = 0; eye < 2; ++eye) {
            glr.glBindFramebuffer(gl::READ_FRAMEBUFFER, fbo);
            glr.glFramebufferTexture2D(gl::READ_FRAMEBUFFER, gl::COLOR_ATTACHMENT0, gl::TEXTURE_2D, report.shading[eye], 0);
            if (glr.glCheckFramebufferStatus(gl::READ_FRAMEBUFFER) != gl::FRAMEBUFFER_COMPLETE) continue;
            copy(fbo, report.shading_width, report.shading_height, false, base + sides[eye] + L"_shading.png");
        }
        glr.glBindFramebuffer(gl::READ_FRAMEBUFFER, 0);
        glr.glDeleteFramebuffers(1, &fbo);
    }
    if (FILE* file = _wfopen((base + L".txt").c_str(), L"w")) {
        std::fprintf(file, "camera %.4f %.4f %.4f\n", report.camera.x, report.camera.y, report.camera.z);
        write_matrix(file, "camera_view", 0, report.camera_view);
        for (int eye = 0; eye < 2; ++eye) {
            write_matrix(file, "view", eye, report.view[eye]);
            write_matrix(file, "projection", eye, report.projection[eye]);
        }
        std::fclose(file);
    }
    g_age = 0;
}

// One picture a frame, some frames after it was copied, so nothing waits for the GPU.
void finish_one() {
    Copy c = std::move(g_copies.front());
    g_copies.erase(g_copies.begin());
    std::vector<uint8_t> raw(static_cast<size_t>(c.width) * c.height * 4);
    glr.glBindBuffer(gl::PIXEL_PACK_BUFFER, c.buffer);
    glr.glGetBufferSubData(gl::PIXEL_PACK_BUFFER, 0, static_cast<GLsizeiptr>(raw.size()), raw.data());
    glr.glBindBuffer(gl::PIXEL_PACK_BUFFER, 0);
    glr.glDeleteBuffers(1, &c.buffer);
    g_saving = true;
    std::thread([c = std::move(c), raw = std::move(raw)] {
        const size_t row = static_cast<size_t>(c.width) * 4;
        std::vector<uint8_t> flipped(raw.size());
        for (int y = 0; y < c.height; ++y)
            std::memcpy(&flipped[y * row], &raw[(c.height - 1 - y) * row], row);
        if (c.opaque)
            for (size_t i = 3; i < flipped.size(); i += 4) flipped[i] = 255;
        if (!assets::save_png(c.path, static_cast<uint32_t>(c.width), static_cast<uint32_t>(c.height), flipped))
            logf("Couldn't save a picture of what your eyes see");
        g_saving = false;
    }).detach();
}

}  // namespace

void request() { g_requested = true; }
bool pending() { return g_requested; }

void step(const GLuint eye_fbo[2], int width, int height, bool menu_open) {
    GLint pack = 0;
    glr.glGetIntegerv(gl::PIXEL_PACK_BUFFER_BINDING, &pack);
    if (!g_copies.empty()) {
        if (++g_age >= 4 && !g_saving) finish_one();
        if (g_copies.empty()) logf("Saved what each eye sees in the logs folder");
    } else if (!g_saving) {
        const uint64_t now = GetTickCount64();
        static const uint64_t began = now;
        static uint64_t menu_at = 0;
        static int automatic = 0, asked = 0;
        if (menu_open) menu_at = now;
        const bool clear = now - menu_at > 1500;  // the menu is out of the way
        if (clear && g_requested.exchange(false)) {
            start(eye_fbo, width, height, L"eyes_" + std::to_wstring(asked++ % 5 + 1));
        } else if (clear && automatic < 2 && now - began > (automatic == 0 ? 45000u : 240000u)) {
            start(eye_fbo, width, height, L"eyes_auto" + std::to_wstring(++automatic));
        }
    }
    glr.glBindBuffer(gl::PIXEL_PACK_BUFFER, static_cast<GLuint>(pack));
}

}  // namespace hvr::eye_shot
