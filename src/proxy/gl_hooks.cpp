#include "gl_hooks.h"

#include <windows.h>

#include <atomic>
#include <cstring>
#include <map>
#include <mutex>
#include <utility>

#include "../core/call_guard.h"
#include "../core/light_fix.h"
#include "census.h"
#include "gl_api.h"
#include "internal.h"
#include "log.h"
#include "stereo.h"
#include "stereo_draw.h"

namespace hvr {
namespace {

template <typename F>
F as(void* p) {
    return reinterpret_cast<F>(p);
}

#define HVR_REAL(name, ret, params) \
    using PFN_##name = ret(APIENTRY*) params; \
    PFN_##name real_##name = nullptr;

HVR_REAL(glShaderSource, void, (GLuint, GLsizei, const GLchar* const*, const GLint*))
HVR_REAL(glAttachShader, void, (GLuint, GLuint))
HVR_REAL(glLinkProgram, void, (GLuint))
HVR_REAL(glObjectLabel, void, (GLenum, GLuint, GLsizei, const GLchar*))
HVR_REAL(glUseProgram, void, (GLuint))
HVR_REAL(glBindFramebuffer, void, (GLenum, GLuint))
HVR_REAL(glBindVertexArray, void, (GLuint))
HVR_REAL(glInvalidateFramebuffer, void, (GLenum, GLsizei, const GLenum*))
HVR_REAL(glCheckFramebufferStatus, GLenum, (GLenum))
HVR_REAL(glBeginTransformFeedback, void, (GLenum))
HVR_REAL(glBindBufferBase, void, (GLenum, GLuint, GLuint))
HVR_REAL(glBindBufferRange, void, (GLenum, GLuint, GLuint, GLintptr, GLsizeiptr))
HVR_REAL(glBufferSubData, void, (GLenum, GLintptr, GLsizeiptr, const void*))
HVR_REAL(glBlitFramebuffer, void, (GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum))
HVR_REAL(glDispatchCompute, void, (GLuint, GLuint, GLuint))
HVR_REAL(glClearBufferfv, void, (GLenum, GLint, const GLfloat*))
HVR_REAL(glClearBufferfi, void, (GLenum, GLint, GLfloat, GLint))
HVR_REAL(glDrawArraysInstanced, void, (GLenum, GLint, GLsizei, GLsizei))
HVR_REAL(glDrawArraysInstancedBaseInstance, void, (GLenum, GLint, GLsizei, GLsizei, GLuint))
HVR_REAL(glDrawElementsInstanced, void, (GLenum, GLsizei, GLenum, const void*, GLsizei))
HVR_REAL(glDrawElementsBaseVertex, void, (GLenum, GLsizei, GLenum, const void*, GLint))
HVR_REAL(glDrawElementsInstancedBaseVertex, void, (GLenum, GLsizei, GLenum, const void*, GLsizei, GLint))
HVR_REAL(glDrawElementsInstancedBaseVertexBaseInstance, void,
         (GLenum, GLsizei, GLenum, const void*, GLsizei, GLint, GLuint))
HVR_REAL(glDrawRangeElements, void, (GLenum, GLuint, GLuint, GLsizei, GLenum, const void*))
HVR_REAL(glDrawRangeElementsBaseVertex, void, (GLenum, GLuint, GLuint, GLsizei, GLenum, const void*, GLint))
HVR_REAL(glMultiDrawArrays, void, (GLenum, const GLint*, const GLsizei*, GLsizei))
HVR_REAL(glMultiDrawElements, void, (GLenum, const GLsizei*, GLenum, const void* const*, GLsizei))
HVR_REAL(glMultiDrawElementsBaseVertex, void,
         (GLenum, const GLsizei*, GLenum, const void* const*, GLsizei, const GLint*))
HVR_REAL(glDrawArraysIndirect, void, (GLenum, const void*))
HVR_REAL(glDrawElementsIndirect, void, (GLenum, GLenum, const void*))
HVR_REAL(glMultiDrawArraysIndirect, void, (GLenum, const void*, GLsizei, GLsizei))
HVR_REAL(glMultiDrawElementsIndirect, void, (GLenum, GLenum, const void*, GLsizei, GLsizei))
HVR_REAL(glActiveTexture, void, (GLenum))
HVR_REAL(glBindTextures, void, (GLuint, GLsizei, const GLuint*))
HVR_REAL(glBindTextureUnit, void, (GLuint, GLuint))
HVR_REAL(glTexBuffer, void, (GLenum, GLenum, GLuint))
HVR_REAL(glBindImageTexture, void, (GLuint, GLuint, GLint, GLboolean, GLint, GLenum, GLenum))
HVR_REAL(glUniformBlockBinding, void, (GLuint, GLuint, GLuint))
HVR_REAL(glBindBuffer, void, (GLenum, GLuint))
HVR_REAL(glBufferData, void, (GLenum, GLsizeiptr, const void*, GLenum))
HVR_REAL(glBufferStorage, void, (GLenum, GLsizeiptr, const void*, GLbitfield))
HVR_REAL(glNamedBufferData, void, (GLuint, GLsizeiptr, const void*, GLenum))
HVR_REAL(glNamedBufferStorage, void, (GLuint, GLsizeiptr, const void*, GLbitfield))
HVR_REAL(glNamedBufferSubData, void, (GLuint, GLintptr, GLsizeiptr, const void*))
HVR_REAL(glMapBuffer, void*, (GLenum, GLenum))
HVR_REAL(glMapBufferRange, void*, (GLenum, GLintptr, GLsizeiptr, GLbitfield))
HVR_REAL(glUnmapBuffer, GLboolean, (GLenum))
HVR_REAL(glFlushMappedBufferRange, void, (GLenum, GLintptr, GLsizeiptr))
HVR_REAL(glMapNamedBuffer, void*, (GLuint, GLenum))
HVR_REAL(glMapNamedBufferRange, void*, (GLuint, GLintptr, GLsizeiptr, GLbitfield))
HVR_REAL(glUnmapNamedBuffer, GLboolean, (GLuint))
HVR_REAL(glFlushMappedNamedBufferRange, void, (GLuint, GLintptr, GLsizeiptr))
HVR_REAL(glUniformMatrix4fv, void, (GLint, GLsizei, GLboolean, const GLfloat*))
HVR_REAL(glUniform3fv, void, (GLint, GLsizei, const GLfloat*))
HVR_REAL(glProgramUniformMatrix4fv, void, (GLuint, GLint, GLsizei, GLboolean, const GLfloat*))
HVR_REAL(glProgramUniform3fv, void, (GLuint, GLint, GLsizei, const GLfloat*))
HVR_REAL(glUniform1fv, void, (GLint, GLsizei, const GLfloat*))
HVR_REAL(glUniform2fv, void, (GLint, GLsizei, const GLfloat*))
HVR_REAL(glUniform4fv, void, (GLint, GLsizei, const GLfloat*))
HVR_REAL(glUniform1iv, void, (GLint, GLsizei, const GLint*))
HVR_REAL(glUniform2iv, void, (GLint, GLsizei, const GLint*))
HVR_REAL(glUniform3iv, void, (GLint, GLsizei, const GLint*))
HVR_REAL(glUniform4iv, void, (GLint, GLsizei, const GLint*))
HVR_REAL(glUniform1f, void, (GLint, GLfloat))
HVR_REAL(glUniform2f, void, (GLint, GLfloat, GLfloat))
HVR_REAL(glUniform3f, void, (GLint, GLfloat, GLfloat, GLfloat))
HVR_REAL(glUniform4f, void, (GLint, GLfloat, GLfloat, GLfloat, GLfloat))
HVR_REAL(glUniform1i, void, (GLint, GLint))
HVR_REAL(glUniform2i, void, (GLint, GLint, GLint))
HVR_REAL(glUniform3i, void, (GLint, GLint, GLint, GLint))
HVR_REAL(glUniform4i, void, (GLint, GLint, GLint, GLint, GLint))
HVR_REAL(glProgramUniform1fv, void, (GLuint, GLint, GLsizei, const GLfloat*))
HVR_REAL(glProgramUniform2fv, void, (GLuint, GLint, GLsizei, const GLfloat*))
HVR_REAL(glProgramUniform4fv, void, (GLuint, GLint, GLsizei, const GLfloat*))
HVR_REAL(glProgramUniform1iv, void, (GLuint, GLint, GLsizei, const GLint*))
HVR_REAL(glProgramUniform1uiv, void, (GLuint, GLint, GLsizei, const GLuint*))
HVR_REAL(glProgramUniform1f, void, (GLuint, GLint, GLfloat))
HVR_REAL(glProgramUniform2f, void, (GLuint, GLint, GLfloat, GLfloat))
HVR_REAL(glProgramUniform3f, void, (GLuint, GLint, GLfloat, GLfloat, GLfloat))
HVR_REAL(glProgramUniform4f, void, (GLuint, GLint, GLfloat, GLfloat, GLfloat, GLfloat))
HVR_REAL(glProgramUniform1i, void, (GLuint, GLint, GLint))
HVR_REAL(glProgramUniform2i, void, (GLuint, GLint, GLint, GLint))
HVR_REAL(glProgramUniform3i, void, (GLuint, GLint, GLint, GLint, GLint))
HVR_REAL(glProgramUniform4i, void, (GLuint, GLint, GLint, GLint, GLint, GLint))
HVR_REAL(glProgramUniform3ui, void, (GLuint, GLint, GLuint, GLuint, GLuint))
HVR_REAL(glVertexAttrib2f, void, (GLuint, GLfloat, GLfloat))
HVR_REAL(glVertexAttribI2i, void, (GLuint, GLint, GLint))
HVR_REAL(glDrawBuffers, void, (GLsizei, const GLenum*))
HVR_REAL(glDeleteFramebuffers, void, (GLsizei, const GLuint*))
HVR_REAL(glDeleteBuffers, void, (GLsizei, const GLuint*))
HVR_REAL(glGenerateMipmap, void, (GLenum))
HVR_REAL(glClearBufferiv, void, (GLenum, GLint, const GLint*))
HVR_REAL(glClearBufferuiv, void, (GLenum, GLint, const GLuint*))
HVR_REAL(glClearTexImage, void, (GLuint, GLint, GLenum, GLenum, const void*))
HVR_REAL(glClearTexSubImage, void,
         (GLuint, GLint, GLint, GLint, GLint, GLsizei, GLsizei, GLsizei, GLenum, GLenum, const void*))
HVR_REAL(glBlendFuncSeparate, void, (GLenum, GLenum, GLenum, GLenum))
HVR_REAL(glBlendFuncSeparatei, void, (GLuint, GLenum, GLenum, GLenum, GLenum))
HVR_REAL(glBlendFunci, void, (GLuint, GLenum, GLenum))
HVR_REAL(glEnablei, void, (GLenum, GLuint))
HVR_REAL(glDisablei, void, (GLenum, GLuint))
// Framebuffer and texture layout changes, so stereo knows to look again.
HVR_REAL(glFramebufferTexture, void, (GLenum, GLenum, GLuint, GLint))
HVR_REAL(glFramebufferTexture2D, void, (GLenum, GLenum, GLenum, GLuint, GLint))
HVR_REAL(glFramebufferTextureLayer, void, (GLenum, GLenum, GLuint, GLint, GLint))
HVR_REAL(glFramebufferRenderbuffer, void, (GLenum, GLenum, GLenum, GLuint))
HVR_REAL(glNamedFramebufferTexture, void, (GLuint, GLenum, GLuint, GLint))
HVR_REAL(glNamedFramebufferTextureLayer, void, (GLuint, GLenum, GLuint, GLint, GLint))
HVR_REAL(glNamedFramebufferRenderbuffer, void, (GLuint, GLenum, GLenum, GLuint))
HVR_REAL(glTexStorage2D, void, (GLenum, GLsizei, GLenum, GLsizei, GLsizei))
HVR_REAL(glTexStorage3D, void, (GLenum, GLsizei, GLenum, GLsizei, GLsizei, GLsizei))
HVR_REAL(glTextureStorage2D, void, (GLuint, GLsizei, GLenum, GLsizei, GLsizei))
HVR_REAL(glTexImage3D, void, (GLenum, GLint, GLint, GLsizei, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*))
HVR_REAL(glRenderbufferStorage, void, (GLenum, GLenum, GLsizei, GLsizei))
HVR_REAL(glRenderbufferStorageMultisample, void, (GLenum, GLsizei, GLenum, GLsizei, GLsizei))
HVR_REAL(glNamedRenderbufferStorage, void, (GLuint, GLenum, GLsizei, GLsizei))

using PFN_wglSwapIntervalEXT = BOOL(WINAPI*)(int);
PFN_wglSwapIntervalEXT real_wglSwapIntervalEXT = nullptr;
std::atomic<int> g_game_interval{1};
std::atomic<bool> g_force_vsync_off{false};

// Times one of Hytale's slow calls for the log's line on the slowest frame.
struct CallTimer {
    stereo::CallKind kind;
    bool on = !internal_call() && stereo::wanted();
    LARGE_INTEGER start{};
    const char* name;  // of the hook it's in
    explicit CallTimer(stereo::CallKind what, const char* hook = __builtin_FUNCTION()) : kind(what), name(hook + 5 /* hook_ */) {
        if (on) QueryPerformanceCounter(&start);
    }
    ~CallTimer() {
        if (!on) return;
        LARGE_INTEGER end;
        QueryPerformanceCounter(&end);
        stereo::add_call_time(kind, end.QuadPart - start.QuadPart, name);
    }
};

#define WATCHING (!internal_call())
// Before Hytale does anything but a doubled draw with what's bound.
#define SETTLE \
    if (WATCHING) stereo::settle()

void APIENTRY hook_glShaderSource(GLuint shader, GLsizei count, const GLchar* const* strings, const GLint* lengths) {
    if (WATCHING) census::on_shader_source(shader, count, strings, lengths);
    if (WATCHING && strings && count > 0) {
        // Shaders that light the world get their lookups fixed for the eyes (off until stereo turns it on).
        std::string source;
        for (GLsizei i = 0; i < count; ++i) {
            if (!strings[i]) continue;
            if (lengths && lengths[i] >= 0)
                source.append(strings[i], static_cast<size_t>(lengths[i]));
            else
                source.append(strings[i]);
        }
        stereo::on_shader_source(shader, source);
        const bool lights = add_light_fix(source), position = add_position_fix(source);
        const bool water = add_water_fix(source), ripple = add_ripple_fix(source), occlusion = add_occlusion_fix(source);
        const bool faces = add_face_fix(source), culling = add_culling_fix(source),
                   corners = add_corner_switch(source), spots = add_shading_samples(source),
                   effects = add_held_effects_fix(source);
        if (lights || position || water || ripple || occlusion || faces || culling || corners || spots ||
            effects) {
            static std::atomic<int> logged_lights{0}, logged_position{0}, logged_water{0}, logged_faces{0}, logged_culling{0};
            static std::atomic<int> logged_spots{0};
            if (lights && logged_lights++ == 0) logf("Stereo: fixing clustered lights in Hytale's lit shaders");
            if (position && logged_position++ == 0) logf("Stereo: fixing where Hytale's shadows and fog are looked up");
            if (water && logged_water++ == 0) logf("Stereo: fixing where Hytale's water is seen from");
            if (faces && logged_faces++ == 0) logf("Stereo: fixing which block faces Hytale drops");
            if (culling && logged_culling++ == 0) logf("Stereo: fixing what Hytale skips as hidden");
            if (spots) logf("Stereo: smoothing Hytale's %s", logged_spots++ == 0 ? "shadows and corner shading" : "shading again");
            static std::atomic<int> logged_effects{0};
            if (effects && logged_effects++ == 0) logf("Stereo: moving held items' effects to the hand that holds each");
            const GLchar* text = source.c_str();
            real_glShaderSource(shader, 1, &text, nullptr);
            return;
        }
    }
    real_glShaderSource(shader, count, strings, lengths);
}
void APIENTRY hook_glAttachShader(GLuint program, GLuint shader) {
    if (WATCHING) census::on_attach(program, shader);
    real_glAttachShader(program, shader);
}
void APIENTRY hook_glLinkProgram(GLuint program) {
    const CallTimer timer(stereo::CallKind::Shader);
    real_glLinkProgram(program);
    stereo::on_link(program);
    if (WATCHING) census::on_link(program);
}
void APIENTRY hook_glObjectLabel(GLenum identifier, GLuint name, GLsizei length, const GLchar* label) {
    if (WATCHING) census::on_label(identifier, name, length, label);
    real_glObjectLabel(identifier, name, length, label);
}
void APIENTRY hook_glUseProgram(GLuint program) {
    if (WATCHING) census::on_use_program(program);
    real_glUseProgram(program);
    if (WATCHING) stereo::on_use_program(program);
}
void APIENTRY hook_glBindFramebuffer(GLenum target, GLuint framebuffer) {
    if (WATCHING) census::on_bind_framebuffer(target, framebuffer);
    real_glBindFramebuffer(target, framebuffer);
    if (WATCHING) stereo::on_bind_framebuffer(target, framebuffer);
}
void APIENTRY hook_glBindVertexArray(GLuint array) {
    if (WATCHING) stereo::before_bind_vertex_array(array);
    real_glBindVertexArray(array);
    if (WATCHING) stereo::on_bind_vertex_array(array);
}
void APIENTRY hook_glInvalidateFramebuffer(GLenum target, GLsizei count, const GLenum* attachments) {
    SETTLE;
    real_glInvalidateFramebuffer(target, count, attachments);
}
GLenum APIENTRY hook_glCheckFramebufferStatus(GLenum target) {
    SETTLE;
    return real_glCheckFramebufferStatus(target);
}
void APIENTRY hook_glBeginTransformFeedback(GLenum mode) {
    SETTLE;
    real_glBeginTransformFeedback(mode);
}
void APIENTRY hook_glBindBufferBase(GLenum target, GLuint index, GLuint buffer) {
    if (WATCHING) census::on_bind_buffer_range(target, index, buffer, 0, -1);
    if (WATCHING) stereo::before_bind_buffer_range(target, index, buffer, 0, -1);
    real_glBindBufferBase(target, index, buffer);
    if (WATCHING) stereo::on_bind_buffer_range(target, index, buffer, 0, -1);
}
void APIENTRY hook_glBindBufferRange(GLenum target, GLuint index, GLuint buffer, GLintptr offset, GLsizeiptr size) {
    if (WATCHING) census::on_bind_buffer_range(target, index, buffer, offset, size);
    if (WATCHING) stereo::before_bind_buffer_range(target, index, buffer, offset, size);
    real_glBindBufferRange(target, index, buffer, offset, size);
    if (WATCHING) stereo::on_bind_buffer_range(target, index, buffer, offset, size);
}
void APIENTRY hook_glBufferSubData(GLenum target, GLintptr offset, GLsizeiptr size, const void* data) {
    const CallTimer timer(stereo::CallKind::Upload);
    if (WATCHING) census::on_buffer_sub_data(target, offset, size, data);
    real_glBufferSubData(target, offset, size, data);
    if (WATCHING) stereo::on_buffer_sub_data(stereo::buffer_bound(target), offset, size, data);
}
void APIENTRY hook_glBlitFramebuffer(GLint sx0, GLint sy0, GLint sx1, GLint sy1, GLint dx0, GLint dy0, GLint dx1,
                                     GLint dy1, GLbitfield mask, GLenum filter) {
    SETTLE;
    if (WATCHING) census::on_blit(sx0, sy0, sx1, sy1, dx0, dy0, dx1, dy1, mask);
    real_glBlitFramebuffer(sx0, sy0, sx1, sy1, dx0, dy0, dx1, dy1, mask, filter);
    if (WATCHING) stereo::after_blit(sx0, sy0, sx1, sy1, dx0, dy0, dx1, dy1, mask, filter);
}
void APIENTRY hook_glDispatchCompute(GLuint x, GLuint y, GLuint z) {
    SETTLE;
    if (WATCHING) census::on_dispatch(x, y, z);
    real_glDispatchCompute(x, y, z);
}
void APIENTRY hook_glClearBufferfv(GLenum buffer, GLint drawbuffer, const GLfloat* value) {
    SETTLE;
    if (WATCHING) census::on_clear_buffer(buffer, drawbuffer);
    real_glClearBufferfv(buffer, drawbuffer, value);
    if (WATCHING) stereo::after_clear_buffer(buffer, drawbuffer, value, 0);
}
void APIENTRY hook_glClearBufferfi(GLenum buffer, GLint drawbuffer, GLfloat depth, GLint stencil) {
    SETTLE;
    if (WATCHING) census::on_clear_buffer(buffer, drawbuffer);
    real_glClearBufferfi(buffer, drawbuffer, depth, stencil);
    if (WATCHING) stereo::after_clear_buffer_fi(buffer, drawbuffer, depth, stencil);
}
void APIENTRY hook_glDrawArraysInstanced(GLenum mode, GLint first, GLsizei count, GLsizei instances) {
    if (WATCHING) census::on_draw("DrawArraysInstanced", mode, count, instances);
    stereo_draw(mode, count, [&] { real_glDrawArraysInstanced(mode, first, count, instances); },
                {}, {[](const BatchedDraw& d) { real_glDrawArraysInstanced(d.mode, d.first, d.count, d.instances); }, mode, 0, count, 0, instances, first, nullptr});
}
void APIENTRY hook_glDrawArraysInstancedBaseInstance(GLenum mode, GLint first, GLsizei count, GLsizei instances,
                                                     GLuint base) {
    if (WATCHING) census::on_draw("DrawArraysInstancedBaseInstance", mode, count, instances);
    stereo_draw(mode, count, [&] { real_glDrawArraysInstancedBaseInstance(mode, first, count, instances, base); });
}
void APIENTRY hook_glDrawElementsInstanced(GLenum mode, GLsizei count, GLenum type, const void* indices,
                                           GLsizei instances) {
    if (WATCHING) census::on_draw("DrawElementsInstanced", mode, count, instances);
    stereo_draw(mode, count, [&] { real_glDrawElementsInstanced(mode, count, type, indices, instances); },
                {true, type, indices, 0},
                {[](const BatchedDraw& d) { real_glDrawElementsInstanced(d.mode, d.count, d.type, d.indices, d.instances); }, mode, type, count, 0, instances, 0, indices});
}
void APIENTRY hook_glDrawElementsBaseVertex(GLenum mode, GLsizei count, GLenum type, const void* indices,
                                            GLint base) {
    if (WATCHING) census::on_draw("DrawElementsBaseVertex", mode, count, 1);
    stereo_draw(mode, count, [&] { real_glDrawElementsBaseVertex(mode, count, type, indices, base); },
                {true, type, indices, base},
                {[](const BatchedDraw& d) { real_glDrawElementsBaseVertex(d.mode, d.count, d.type, d.indices, d.base); }, mode, type, count, base, 1, 0, indices});
}
void APIENTRY hook_glDrawElementsInstancedBaseVertex(GLenum mode, GLsizei count, GLenum type, const void* indices,
                                                     GLsizei instances, GLint base) {
    if (WATCHING) census::on_draw("DrawElementsInstancedBaseVertex", mode, count, instances);
    stereo_draw(mode, count, [&] { real_glDrawElementsInstancedBaseVertex(mode, count, type, indices, instances, base); },
                {true, type, indices, base},
                {[](const BatchedDraw& d) { real_glDrawElementsInstancedBaseVertex(d.mode, d.count, d.type, d.indices, d.instances, d.base); }, mode, type, count, base, instances, 0, indices});
}
void APIENTRY hook_glDrawElementsInstancedBaseVertexBaseInstance(GLenum mode, GLsizei count, GLenum type,
                                                                 const void* indices, GLsizei instances, GLint base,
                                                                 GLuint base_instance) {
    if (WATCHING) census::on_draw("DrawElementsInstancedBaseVertexBaseInstance", mode, count, instances);
    stereo_draw(mode, count, [&] { real_glDrawElementsInstancedBaseVertexBaseInstance(mode, count, type, indices, instances, base, base_instance); });
}
void APIENTRY hook_glDrawRangeElements(GLenum mode, GLuint start, GLuint end, GLsizei count, GLenum type,
                                       const void* indices) {
    if (WATCHING) census::on_draw("DrawRangeElements", mode, count, 1);
    stereo_draw(mode, count, [&] { real_glDrawRangeElements(mode, start, end, count, type, indices); },
                {true, type, indices, 0},
                {[](const BatchedDraw& d) { real_glDrawRangeElements(d.mode, 0, 0xFFFFFFFFu, d.count, d.type, d.indices); }, mode, type, count, 0, 1, 0, indices});
}
void APIENTRY hook_glDrawRangeElementsBaseVertex(GLenum mode, GLuint start, GLuint end, GLsizei count, GLenum type,
                                                 const void* indices, GLint base) {
    if (WATCHING) census::on_draw("DrawRangeElementsBaseVertex", mode, count, 1);
    stereo_draw(mode, count, [&] { real_glDrawRangeElementsBaseVertex(mode, start, end, count, type, indices, base); },
                {true, type, indices, base},
                {[](const BatchedDraw& d) { real_glDrawRangeElementsBaseVertex(d.mode, 0, 0xFFFFFFFFu, d.count, d.type, d.indices, d.base); }, mode, type, count, base, 1, 0, indices});
}
void APIENTRY hook_glMultiDrawArrays(GLenum mode, const GLint* first, const GLsizei* count, GLsizei draws) {
    if (WATCHING) census::on_draw("MultiDrawArrays", mode, draws, 1);
    stereo_draw(mode, draws, [&] { real_glMultiDrawArrays(mode, first, count, draws); });
}
void APIENTRY hook_glMultiDrawElements(GLenum mode, const GLsizei* count, GLenum type, const void* const* indices,
                                       GLsizei draws) {
    if (WATCHING) census::on_draw("MultiDrawElements", mode, draws, 1);
    stereo_draw(mode, draws, [&] { real_glMultiDrawElements(mode, count, type, indices, draws); });
}
void APIENTRY hook_glMultiDrawElementsBaseVertex(GLenum mode, const GLsizei* count, GLenum type,
                                                 const void* const* indices, GLsizei draws, const GLint* base) {
    if (WATCHING) census::on_draw("MultiDrawElementsBaseVertex", mode, draws, 1);
    stereo_draw(mode, draws, [&] { real_glMultiDrawElementsBaseVertex(mode, count, type, indices, draws, base); });
}
void APIENTRY hook_glDrawArraysIndirect(GLenum mode, const void* indirect) {
    if (WATCHING) census::on_draw("DrawArraysIndirect", mode, 0, 0);
    stereo_draw(mode, 0, [&] { real_glDrawArraysIndirect(mode, indirect); });
}
void APIENTRY hook_glDrawElementsIndirect(GLenum mode, GLenum type, const void* indirect) {
    if (WATCHING) census::on_draw("DrawElementsIndirect", mode, 0, 0);
    stereo_draw(mode, 0, [&] { real_glDrawElementsIndirect(mode, type, indirect); });
}
void APIENTRY hook_glMultiDrawArraysIndirect(GLenum mode, const void* indirect, GLsizei draws, GLsizei stride) {
    if (WATCHING) census::on_draw("MultiDrawArraysIndirect", mode, draws, 0);
    stereo_draw(mode, draws, [&] { real_glMultiDrawArraysIndirect(mode, indirect, draws, stride); });
}
void APIENTRY hook_glMultiDrawElementsIndirect(GLenum mode, GLenum type, const void* indirect, GLsizei draws,
                                               GLsizei stride) {
    if (WATCHING) census::on_draw("MultiDrawElementsIndirect", mode, draws, 0);
    stereo_draw(mode, draws, [&] { real_glMultiDrawElementsIndirect(mode, type, indirect, draws, stride); });
}

void APIENTRY hook_glActiveTexture(GLenum unit) {
    real_glActiveTexture(unit);
    if (WATCHING) stereo::on_active_texture(unit);
}
void APIENTRY hook_glBindTextures(GLuint first, GLsizei count, const GLuint* textures) {
    real_glBindTextures(first, count, textures);
    if (WATCHING) stereo::on_bind_textures(first, count, textures);
}
void APIENTRY hook_glBindTextureUnit(GLuint unit, GLuint texture) {
    real_glBindTextureUnit(unit, texture);
    if (WATCHING) stereo::on_bind_texture_unit(unit, texture);
}
void APIENTRY hook_glBindImageTexture(GLuint unit, GLuint texture, GLint level, GLboolean layered, GLint layer,
                                      GLenum access, GLenum format) {
    real_glBindImageTexture(unit, texture, level, layered, layer, access, format);
    if (WATCHING) stereo::on_bind_image_texture(unit, texture, level, layered, layer, access, format);
}
void APIENTRY hook_glUniformBlockBinding(GLuint program, GLuint index, GLuint binding) {
    real_glUniformBlockBinding(program, index, binding);
    if (WATCHING) stereo::on_uniform_block_binding(program, index, binding);
}
void APIENTRY hook_glTexBuffer(GLenum target, GLenum format, GLuint buffer) {
    if (WATCHING) stereo::end_run("glTexBuffer");
    real_glTexBuffer(target, format, buffer);
    if (WATCHING) stereo::on_tex_buffer(buffer);
}
void APIENTRY hook_glBindBuffer(GLenum target, GLuint buffer) {
    // These two don't change what a draw uses.
    if (target != gl::ARRAY_BUFFER && target != gl::UNIFORM_BUFFER) stereo::end_run("glBindBuffer");
    real_glBindBuffer(target, buffer);
    if (WATCHING) stereo::on_bind_buffer(target, buffer);
}
void APIENTRY hook_glBufferData(GLenum target, GLsizeiptr size, const void* data, GLenum usage) {
    const CallTimer timer(stereo::CallKind::Upload);
    real_glBufferData(target, size, data, usage);
    if (WATCHING) stereo::on_buffer_data(stereo::buffer_bound(target), size, data);
}
void APIENTRY hook_glBufferStorage(GLenum target, GLsizeiptr size, const void* data, GLbitfield flags) {
    const CallTimer timer(stereo::CallKind::Upload);
    real_glBufferStorage(target, size, data, flags);
    if (WATCHING) stereo::on_buffer_data(stereo::buffer_bound(target), size, data);
}
void APIENTRY hook_glNamedBufferData(GLuint buffer, GLsizeiptr size, const void* data, GLenum usage) {
    const CallTimer timer(stereo::CallKind::Upload);
    real_glNamedBufferData(buffer, size, data, usage);
    if (WATCHING) stereo::on_buffer_data(buffer, size, data);
}
void APIENTRY hook_glNamedBufferStorage(GLuint buffer, GLsizeiptr size, const void* data, GLbitfield flags) {
    const CallTimer timer(stereo::CallKind::Upload);
    real_glNamedBufferStorage(buffer, size, data, flags);
    if (WATCHING) stereo::on_buffer_data(buffer, size, data);
}
void APIENTRY hook_glNamedBufferSubData(GLuint buffer, GLintptr offset, GLsizeiptr size, const void* data) {
    const CallTimer timer(stereo::CallKind::Upload);
    real_glNamedBufferSubData(buffer, offset, size, data);
    if (WATCHING) stereo::on_buffer_sub_data(buffer, offset, size, data);
}
void APIENTRY hook_glDeleteBuffers(GLsizei count, const GLuint* buffers) {
    if (WATCHING) {
        stereo::end_run("glDeleteBuffers");
        stereo::on_delete_buffers(count, buffers);
    }
    real_glDeleteBuffers(count, buffers);
}
void* APIENTRY hook_glMapBuffer(GLenum target, GLenum access) {
    const CallTimer timer(stereo::CallKind::Upload);
    void* pointer = real_glMapBuffer(target, access);
    // Whole-buffer maps: the shadow learns the length from BufferData.
    if (WATCHING) stereo::on_map(stereo::buffer_bound(target), 0, 0, 0, pointer);
    return pointer;
}
void* APIENTRY hook_glMapBufferRange(GLenum target, GLintptr offset, GLsizeiptr length, GLbitfield access) {
    const CallTimer timer(stereo::CallKind::Upload);
    void* pointer = real_glMapBufferRange(target, offset, length, access);
    if (WATCHING) stereo::on_map(stereo::buffer_bound(target), offset, length, access, pointer);
    return pointer;
}
GLboolean APIENTRY hook_glUnmapBuffer(GLenum target) {
    const CallTimer timer(stereo::CallKind::Upload);
    if (WATCHING) stereo::on_unmap(stereo::buffer_bound(target));
    return real_glUnmapBuffer(target);
}
void APIENTRY hook_glFlushMappedBufferRange(GLenum target, GLintptr offset, GLsizeiptr length) {
    if (WATCHING) stereo::on_flush(stereo::buffer_bound(target), offset, length);
    real_glFlushMappedBufferRange(target, offset, length);
}
void* APIENTRY hook_glMapNamedBuffer(GLuint buffer, GLenum access) {
    const CallTimer timer(stereo::CallKind::Upload);
    void* pointer = real_glMapNamedBuffer(buffer, access);
    if (WATCHING) stereo::on_map(buffer, 0, 0, 0, pointer);
    return pointer;
}
void* APIENTRY hook_glMapNamedBufferRange(GLuint buffer, GLintptr offset, GLsizeiptr length, GLbitfield access) {
    const CallTimer timer(stereo::CallKind::Upload);
    void* pointer = real_glMapNamedBufferRange(buffer, offset, length, access);
    if (WATCHING) stereo::on_map(buffer, offset, length, access, pointer);
    return pointer;
}
GLboolean APIENTRY hook_glUnmapNamedBuffer(GLuint buffer) {
    const CallTimer timer(stereo::CallKind::Upload);
    if (WATCHING) stereo::on_unmap(buffer);
    return real_glUnmapNamedBuffer(buffer);
}
void APIENTRY hook_glFlushMappedNamedBufferRange(GLuint buffer, GLintptr offset, GLsizeiptr length) {
    if (WATCHING) stereo::on_flush(buffer, offset, length);
    real_glFlushMappedNamedBufferRange(buffer, offset, length);
}
void transpose_into(const GLfloat* in, GLfloat* out) {
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) out[c * 4 + r] = in[r * 4 + c];
}
void record_matrix(GLuint program, GLint location, GLsizei count, GLboolean transpose, const GLfloat* value) {
    if (!transpose) {
        stereo::on_uniform(program, location, count, value, 16);
        return;
    }
    GLfloat m[16];
    for (GLsizei i = 0; i < count && i < 4; ++i) {
        transpose_into(value + i * 16, m);
        stereo::on_uniform(program, location + i, 1, m, 16);
    }
}
void APIENTRY hook_glUniformMatrix4fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat* value) {
    const bool followed = WATCHING && stereo::before_uniform(stereo::current_program(), location, transpose ? 0 : count,
                                                             UniformKind::Matrix4, value);
    real_glUniformMatrix4fv(location, count, transpose, value);
    if (followed) return;
    if (WATCHING && stereo::wanted() && count == 1 && !transpose)
        stereo::on_model_matrix(stereo::current_program(), location, value);
    if (WATCHING && stereo::wanted()) record_matrix(stereo::current_program(), location, count, transpose, value);
}
void APIENTRY hook_glUniform3fv(GLint location, GLsizei count, const GLfloat* value) {
    const bool followed =
        WATCHING && stereo::before_uniform(stereo::current_program(), location, count, UniformKind::F3, value);
    real_glUniform3fv(location, count, value);
    if (followed) return;
    if (WATCHING && stereo::wanted()) stereo::on_uniform(stereo::current_program(), location, count, value, 3);
}
void APIENTRY hook_glProgramUniformMatrix4fv(GLuint program, GLint location, GLsizei count, GLboolean transpose,
                                             const GLfloat* value) {
    const bool followed =
        WATCHING && stereo::before_uniform(program, location, transpose ? 0 : count, UniformKind::Matrix4, value);
    real_glProgramUniformMatrix4fv(program, location, count, transpose, value);
    if (followed) return;
    if (WATCHING && stereo::wanted() && count == 1 && !transpose) stereo::on_model_matrix(program, location, value);
    if (WATCHING && stereo::wanted()) record_matrix(program, location, count, transpose, value);
}
void APIENTRY hook_glProgramUniform3fv(GLuint program, GLint location, GLsizei count, const GLfloat* value) {
    const bool followed = WATCHING && stereo::before_uniform(program, location, count, UniformKind::F3, value);
    real_glProgramUniform3fv(program, location, count, value);
    if (followed) return;
    if (WATCHING && stereo::wanted()) stereo::on_uniform(program, location, count, value, 3);
}
// The other ways to set a uniform, followed only for runs of draws.
#define HVR_UNIFORM_V(name, kind, type)                                         \
    void APIENTRY hook_##name(GLint location, GLsizei count, const type* value) { \
        if (WATCHING) stereo::before_uniform(stereo::current_program(), location, count, kind, value); \
        real_##name(location, count, value);                                    \
    }
HVR_UNIFORM_V(glUniform1fv, UniformKind::F1, GLfloat)
HVR_UNIFORM_V(glUniform2fv, UniformKind::F2, GLfloat)
HVR_UNIFORM_V(glUniform4fv, UniformKind::F4, GLfloat)
HVR_UNIFORM_V(glUniform1iv, UniformKind::I1, GLint)
HVR_UNIFORM_V(glUniform3iv, UniformKind::I3, GLint)
HVR_UNIFORM_V(glUniform4iv, UniformKind::I4, GLint)
#undef HVR_UNIFORM_V
void APIENTRY hook_glUniform2iv(GLint location, GLsizei count, const GLint* value) {
    if (WATCHING) stereo::before_uniform(stereo::current_program(), location, count, UniformKind::I2, value);
    real_glUniform2iv(location, count, value);
    if (WATCHING && stereo::wanted() && count == 1 && value) stereo::on_uniform_2i(stereo::current_program(), location, value[1]);
}
template <typename T, size_t N>
void one_uniform(GLint location, UniformKind kind, const T (&value)[N]) {
    if (WATCHING) stereo::before_uniform(stereo::current_program(), location, 1, kind, value);
}
void APIENTRY hook_glUniform1f(GLint location, GLfloat x) {
    one_uniform(location, UniformKind::F1, {x});
    real_glUniform1f(location, x);
}
void APIENTRY hook_glUniform2f(GLint location, GLfloat x, GLfloat y) {
    one_uniform(location, UniformKind::F2, {x, y});
    real_glUniform2f(location, x, y);
}
void APIENTRY hook_glUniform3f(GLint location, GLfloat x, GLfloat y, GLfloat z) {
    one_uniform(location, UniformKind::F3, {x, y, z});
    real_glUniform3f(location, x, y, z);
}
void APIENTRY hook_glUniform4f(GLint location, GLfloat x, GLfloat y, GLfloat z, GLfloat w) {
    one_uniform(location, UniformKind::F4, {x, y, z, w});
    real_glUniform4f(location, x, y, z, w);
}
void APIENTRY hook_glUniform1i(GLint location, GLint x) {
    one_uniform(location, UniformKind::I1, {x});
    real_glUniform1i(location, x);
}
void APIENTRY hook_glUniform2i(GLint location, GLint x, GLint y) {
    one_uniform(location, UniformKind::I2, {x, y});
    real_glUniform2i(location, x, y);
    if (WATCHING && stereo::wanted()) stereo::on_uniform_2i(stereo::current_program(), location, y);
}
void APIENTRY hook_glUniform3i(GLint location, GLint x, GLint y, GLint z) {
    one_uniform(location, UniformKind::I3, {x, y, z});
    real_glUniform3i(location, x, y, z);
}
void APIENTRY hook_glUniform4i(GLint location, GLint x, GLint y, GLint z, GLint w) {
    one_uniform(location, UniformKind::I4, {x, y, z, w});
    real_glUniform4i(location, x, y, z, w);
}
// Hytale itself sets every uniform this way, whichever program is in use.
#define HVR_PROGRAM_UNIFORM_V(name, kind, type)                                                 \
    void APIENTRY hook_##name(GLuint program, GLint location, GLsizei count, const type* value) { \
        if (WATCHING) stereo::before_uniform(program, location, count, kind, value);            \
        real_##name(program, location, count, value);                                           \
    }
HVR_PROGRAM_UNIFORM_V(glProgramUniform1fv, UniformKind::F1, GLfloat)
HVR_PROGRAM_UNIFORM_V(glProgramUniform2fv, UniformKind::F2, GLfloat)
HVR_PROGRAM_UNIFORM_V(glProgramUniform4fv, UniformKind::F4, GLfloat)
HVR_PROGRAM_UNIFORM_V(glProgramUniform1iv, UniformKind::I1, GLint)
HVR_PROGRAM_UNIFORM_V(glProgramUniform1uiv, UniformKind::U1, GLuint)
#undef HVR_PROGRAM_UNIFORM_V
template <typename T, size_t N>
void one_program_uniform(GLuint program, GLint location, UniformKind kind, const T (&value)[N]) {
    if (WATCHING) stereo::before_uniform(program, location, 1, kind, value);
}
void APIENTRY hook_glProgramUniform1f(GLuint program, GLint location, GLfloat x) {
    one_program_uniform(program, location, UniformKind::F1, {x});
    real_glProgramUniform1f(program, location, x);
}
void APIENTRY hook_glProgramUniform2f(GLuint program, GLint location, GLfloat x, GLfloat y) {
    one_program_uniform(program, location, UniformKind::F2, {x, y});
    real_glProgramUniform2f(program, location, x, y);
}
void APIENTRY hook_glProgramUniform3f(GLuint program, GLint location, GLfloat x, GLfloat y, GLfloat z) {
    one_program_uniform(program, location, UniformKind::F3, {x, y, z});
    real_glProgramUniform3f(program, location, x, y, z);
}
void APIENTRY hook_glProgramUniform4f(GLuint program, GLint location, GLfloat x, GLfloat y, GLfloat z, GLfloat w) {
    one_program_uniform(program, location, UniformKind::F4, {x, y, z, w});
    real_glProgramUniform4f(program, location, x, y, z, w);
}
void APIENTRY hook_glProgramUniform1i(GLuint program, GLint location, GLint x) {
    one_program_uniform(program, location, UniformKind::I1, {x});
    real_glProgramUniform1i(program, location, x);
}
void APIENTRY hook_glProgramUniform2i(GLuint program, GLint location, GLint x, GLint y) {
    one_program_uniform(program, location, UniformKind::I2, {x, y});
    real_glProgramUniform2i(program, location, x, y);
    if (WATCHING && stereo::wanted()) stereo::on_uniform_2i(program, location, y);
}
void APIENTRY hook_glProgramUniform3i(GLuint program, GLint location, GLint x, GLint y, GLint z) {
    one_program_uniform(program, location, UniformKind::I3, {x, y, z});
    real_glProgramUniform3i(program, location, x, y, z);
}
void APIENTRY hook_glProgramUniform4i(GLuint program, GLint location, GLint x, GLint y, GLint z, GLint w) {
    one_program_uniform(program, location, UniformKind::I4, {x, y, z, w});
    real_glProgramUniform4i(program, location, x, y, z, w);
}
void APIENTRY hook_glProgramUniform3ui(GLuint program, GLint location, GLuint x, GLuint y, GLuint z) {
    one_program_uniform(program, location, UniformKind::U3, {x, y, z});
    real_glProgramUniform3ui(program, location, x, y, z);
}
// Constant vertex attributes.
void APIENTRY hook_glVertexAttrib2f(GLuint index, GLfloat x, GLfloat y) {
    const GLfloat value[2] = {x, y};
    if (WATCHING) stereo::before_attribute(index, UniformKind::AttributeF2, value);
    real_glVertexAttrib2f(index, x, y);
}
void APIENTRY hook_glVertexAttribI2i(GLuint index, GLint x, GLint y) {
    const GLint value[2] = {x, y};
    if (WATCHING) stereo::before_attribute(index, UniformKind::AttributeI2, value);
    real_glVertexAttribI2i(index, x, y);
}
void APIENTRY hook_glDrawBuffers(GLsizei count, const GLenum* buffers) {
    SETTLE;
    real_glDrawBuffers(count, buffers);
    if (WATCHING) stereo::on_draw_buffers(count, buffers);
}
void APIENTRY hook_glDeleteFramebuffers(GLsizei count, const GLuint* framebuffers) {
    SETTLE;
    if (WATCHING) stereo::on_delete_framebuffers(count, framebuffers);
    real_glDeleteFramebuffers(count, framebuffers);
}
void APIENTRY hook_glFramebufferTexture(GLenum a, GLenum b, GLuint c, GLint d) {
    SETTLE;
    real_glFramebufferTexture(a, b, c, d);
    if (WATCHING) stereo::on_attach_bound(a, b, c);
}
void APIENTRY hook_glFramebufferTexture2D(GLenum a, GLenum b, GLenum c, GLuint d, GLint e) {
    SETTLE;
    real_glFramebufferTexture2D(a, b, c, d, e);
    if (WATCHING) stereo::on_attach_bound(a, b, d);
}
void APIENTRY hook_glFramebufferTextureLayer(GLenum a, GLenum b, GLuint c, GLint d, GLint e) {
    SETTLE;
    real_glFramebufferTextureLayer(a, b, c, d, e);
    if (WATCHING) stereo::on_attach_bound(a, b, 0);
}
void APIENTRY hook_glFramebufferRenderbuffer(GLenum a, GLenum b, GLenum c, GLuint d) {
    SETTLE;
    real_glFramebufferRenderbuffer(a, b, c, d);
    if (WATCHING) stereo::on_attach_bound(a, b, 0);
}
void APIENTRY hook_glNamedFramebufferTexture(GLuint a, GLenum b, GLuint c, GLint d) {
    real_glNamedFramebufferTexture(a, b, c, d);
    if (WATCHING) stereo::on_attach(a, b, c);
}
void APIENTRY hook_glNamedFramebufferTextureLayer(GLuint a, GLenum b, GLuint c, GLint d, GLint e) {
    real_glNamedFramebufferTextureLayer(a, b, c, d, e);
    if (WATCHING) stereo::on_attach(a, b, 0);
}
void APIENTRY hook_glNamedFramebufferRenderbuffer(GLuint a, GLenum b, GLenum c, GLuint d) {
    real_glNamedFramebufferRenderbuffer(a, b, c, d);
    if (WATCHING) stereo::on_attach(a, b, 0);
}
void APIENTRY hook_glTexStorage2D(GLenum a, GLsizei b, GLenum c, GLsizei d, GLsizei e) {
    const CallTimer timer(stereo::CallKind::Upload);
    real_glTexStorage2D(a, b, c, d, e);
    if (WATCHING) stereo::on_bound_texture_change(a);
}
void APIENTRY hook_glTexStorage3D(GLenum a, GLsizei b, GLenum c, GLsizei d, GLsizei e, GLsizei f) {
    const CallTimer timer(stereo::CallKind::Upload);
    real_glTexStorage3D(a, b, c, d, e, f);
    if (WATCHING) stereo::on_bound_texture_change(a);
}
void APIENTRY hook_glTextureStorage2D(GLuint a, GLsizei b, GLenum c, GLsizei d, GLsizei e) {
    const CallTimer timer(stereo::CallKind::Upload);
    real_glTextureStorage2D(a, b, c, d, e);
    if (WATCHING) stereo::on_texture_change(a);
}
void APIENTRY hook_glTexImage3D(GLenum a, GLint b, GLint c, GLsizei d, GLsizei e, GLsizei f, GLint g, GLenum h, GLenum i, const void* j) {
    const CallTimer timer(stereo::CallKind::Upload);
    real_glTexImage3D(a, b, c, d, e, f, g, h, i, j);
    if (WATCHING) stereo::on_bound_texture_change(a);
}
void APIENTRY hook_glRenderbufferStorage(GLenum a, GLenum b, GLsizei c, GLsizei d) {
    real_glRenderbufferStorage(a, b, c, d);
    if (WATCHING) stereo::on_layout_change();
}
void APIENTRY hook_glRenderbufferStorageMultisample(GLenum a, GLsizei b, GLenum c, GLsizei d, GLsizei e) {
    real_glRenderbufferStorageMultisample(a, b, c, d, e);
    if (WATCHING) stereo::on_layout_change();
}
void APIENTRY hook_glNamedRenderbufferStorage(GLuint a, GLenum b, GLsizei c, GLsizei d) {
    real_glNamedRenderbufferStorage(a, b, c, d);
    if (WATCHING) stereo::on_layout_change();
}
// Blend state for stereo's tracking (draw buffer 0 is the one it cares about).
void APIENTRY hook_glBlendFuncSeparate(GLenum a, GLenum b, GLenum c, GLenum d) {
    real_glBlendFuncSeparate(a, b, c, d);
    if (WATCHING) stereo::on_blend_func(a, b, c, d);
}
void APIENTRY hook_glBlendFuncSeparatei(GLuint buf, GLenum a, GLenum b, GLenum c, GLenum d) {
    real_glBlendFuncSeparatei(buf, a, b, c, d);
    if (WATCHING && buf == 0) stereo::on_blend_func(a, b, c, d);
}
void APIENTRY hook_glBlendFunci(GLuint buf, GLenum a, GLenum b) {
    real_glBlendFunci(buf, a, b);
    if (WATCHING && buf == 0) stereo::on_blend_func(a, b, a, b);
}
void APIENTRY hook_glEnablei(GLenum cap, GLuint index) {
    real_glEnablei(cap, index);
    if (WATCHING && index == 0) stereo::on_enable(cap, true);
}
void APIENTRY hook_glDisablei(GLenum cap, GLuint index) {
    real_glDisablei(cap, index);
    if (WATCHING && index == 0) stereo::on_enable(cap, false);
}
void APIENTRY hook_glGenerateMipmap(GLenum target) {
    const CallTimer timer(stereo::CallKind::Upload);
    real_glGenerateMipmap(target);
    if (WATCHING) stereo::after_generate_mipmap(target);
}
void APIENTRY hook_glClearBufferiv(GLenum buffer, GLint drawbuffer, const GLint* value) {
    SETTLE;
    if (WATCHING) census::on_clear_buffer(buffer, drawbuffer);
    real_glClearBufferiv(buffer, drawbuffer, value);
    if (WATCHING) stereo::after_clear_buffer(buffer, drawbuffer, value, 1);
}
void APIENTRY hook_glClearBufferuiv(GLenum buffer, GLint drawbuffer, const GLuint* value) {
    SETTLE;
    if (WATCHING) census::on_clear_buffer(buffer, drawbuffer);
    real_glClearBufferuiv(buffer, drawbuffer, value);
    if (WATCHING) stereo::after_clear_buffer(buffer, drawbuffer, value, 2);
}
void APIENTRY hook_glClearTexImage(GLuint texture, GLint level, GLenum format, GLenum type, const void* data) {
    real_glClearTexImage(texture, level, format, type, data);
    if (WATCHING) stereo::after_clear_texture(texture, level, format, type, data);
}
void APIENTRY hook_glClearTexSubImage(GLuint texture, GLint level, GLint x, GLint y, GLint z, GLsizei width,
                                      GLsizei height, GLsizei depth, GLenum format, GLenum type, const void* data) {
    real_glClearTexSubImage(texture, level, x, y, z, width, height, depth, format, type, data);
    if (WATCHING) stereo::after_clear_texture_part(texture, level, x, y, z, width, height, depth, format, type, data);
}

// Only timed.
#define HVR_TIMED(name, ret, kind, params, args) \
    using PFN_##name = ret(APIENTRY*) params; \
    PFN_##name real_##name = nullptr; \
    ret APIENTRY hook_##name params { \
        const CallTimer timer(stereo::CallKind::kind); \
        return real_##name args; \
    }
HVR_TIMED(glCompileShader, void, Shader, (GLuint a), (a))
HVR_TIMED(glGetShaderiv, void, Shader, (GLuint a, GLenum b, GLint* c), (a, b, c))
HVR_TIMED(glGetProgramiv, void, Shader, (GLuint a, GLenum b, GLint* c), (a, b, c))
HVR_TIMED(glClientWaitSync, GLenum, Wait, (void* a, GLbitfield b, uint64_t c), (a, b, c))
HVR_TIMED(glGetBufferSubData, void, Wait, (GLenum a, GLintptr b, GLsizeiptr c, void* d), (a, b, c, d))
HVR_TIMED(glFinish, void, Wait, (), ())
HVR_TIMED(glReadPixels, void, Wait, (GLint a, GLint b, GLsizei c, GLsizei d, GLenum e, GLenum f, void* g), (a, b, c, d, e, f, g))
HVR_TIMED(glGetTexImage, void, Wait, (GLenum a, GLint b, GLenum c, GLenum d, void* e), (a, b, c, d, e))
HVR_TIMED(glTexSubImage2D, void, Upload,
          (GLenum a, GLint b, GLint c, GLint d, GLsizei e, GLsizei f, GLenum g, GLenum h, const void* i),
          (a, b, c, d, e, f, g, h, i))
HVR_TIMED(glTexSubImage3D, void, Upload,
          (GLenum a, GLint b, GLint c, GLint d, GLint e, GLsizei f, GLsizei g, GLsizei h, GLenum i, GLenum j, const void* k),
          (a, b, c, d, e, f, g, h, i, j, k))
HVR_TIMED(glCompressedTexSubImage3D, void, Upload,
          (GLenum a, GLint b, GLint c, GLint d, GLint e, GLsizei f, GLsizei g, GLsizei h, GLenum i, GLsizei j, const void* k),
          (a, b, c, d, e, f, g, h, i, j, k))
HVR_TIMED(glCopyBufferSubData, void, Upload, (GLenum a, GLenum b, GLintptr c, GLintptr d, GLsizeiptr e), (a, b, c, d, e))

BOOL WINAPI hook_wglSwapIntervalEXT(int interval) {
    g_game_interval = interval;
    return real_wglSwapIntervalEXT(g_force_vsync_off ? 0 : interval);
}

struct Hook {
    const char* name;
    void* hook;
    void** real;
};

#define HVR_HOOK(name) {#name, reinterpret_cast<void*>(&hook_##name), reinterpret_cast<void**>(&real_##name)}

const Hook kHooks[] = {
    HVR_HOOK(glShaderSource),
    HVR_HOOK(glAttachShader),
    HVR_HOOK(glLinkProgram),
    HVR_HOOK(glObjectLabel),
    HVR_HOOK(glUseProgram),
    HVR_HOOK(glBindFramebuffer),
    HVR_HOOK(glBindVertexArray),
    HVR_HOOK(glInvalidateFramebuffer),
    HVR_HOOK(glCheckFramebufferStatus),
    HVR_HOOK(glBeginTransformFeedback),
    HVR_HOOK(glBindBufferBase),
    HVR_HOOK(glBindBufferRange),
    HVR_HOOK(glBufferSubData),
    HVR_HOOK(glBlitFramebuffer),
    HVR_HOOK(glDispatchCompute),
    HVR_HOOK(glClearBufferfv),
    HVR_HOOK(glClearBufferfi),
    HVR_HOOK(glDrawArraysInstanced),
    HVR_HOOK(glDrawArraysInstancedBaseInstance),
    HVR_HOOK(glDrawElementsInstanced),
    HVR_HOOK(glDrawElementsBaseVertex),
    HVR_HOOK(glDrawElementsInstancedBaseVertex),
    HVR_HOOK(glDrawElementsInstancedBaseVertexBaseInstance),
    HVR_HOOK(glDrawRangeElements),
    HVR_HOOK(glDrawRangeElementsBaseVertex),
    HVR_HOOK(glMultiDrawArrays),
    HVR_HOOK(glMultiDrawElements),
    HVR_HOOK(glMultiDrawElementsBaseVertex),
    HVR_HOOK(glDrawArraysIndirect),
    HVR_HOOK(glDrawElementsIndirect),
    HVR_HOOK(glMultiDrawArraysIndirect),
    HVR_HOOK(glMultiDrawElementsIndirect),
    HVR_HOOK(glActiveTexture),
    HVR_HOOK(glBindTextures),
    HVR_HOOK(glBindTextureUnit),
    HVR_HOOK(glBindImageTexture),
    HVR_HOOK(glUniformBlockBinding),
    HVR_HOOK(glTexBuffer),
    HVR_HOOK(glBindBuffer),
    HVR_HOOK(glBufferData),
    HVR_HOOK(glBufferStorage),
    HVR_HOOK(glNamedBufferData),
    HVR_HOOK(glNamedBufferStorage),
    HVR_HOOK(glNamedBufferSubData),
    HVR_HOOK(glMapBuffer),
    HVR_HOOK(glMapBufferRange),
    HVR_HOOK(glUnmapBuffer),
    HVR_HOOK(glFlushMappedBufferRange),
    HVR_HOOK(glMapNamedBuffer),
    HVR_HOOK(glMapNamedBufferRange),
    HVR_HOOK(glUnmapNamedBuffer),
    HVR_HOOK(glFlushMappedNamedBufferRange),
    HVR_HOOK(glUniformMatrix4fv),
    HVR_HOOK(glUniform3fv),
    HVR_HOOK(glUniform1fv),
    HVR_HOOK(glUniform2fv),
    HVR_HOOK(glUniform4fv),
    HVR_HOOK(glUniform1iv),
    HVR_HOOK(glUniform2iv),
    HVR_HOOK(glUniform3iv),
    HVR_HOOK(glUniform4iv),
    HVR_HOOK(glUniform1f),
    HVR_HOOK(glUniform2f),
    HVR_HOOK(glUniform3f),
    HVR_HOOK(glUniform4f),
    HVR_HOOK(glUniform1i),
    HVR_HOOK(glUniform2i),
    HVR_HOOK(glUniform3i),
    HVR_HOOK(glUniform4i),
    HVR_HOOK(glProgramUniformMatrix4fv),
    HVR_HOOK(glProgramUniform3fv),
    HVR_HOOK(glProgramUniform1fv),
    HVR_HOOK(glProgramUniform2fv),
    HVR_HOOK(glProgramUniform4fv),
    HVR_HOOK(glProgramUniform1iv),
    HVR_HOOK(glProgramUniform1uiv),
    HVR_HOOK(glProgramUniform1f),
    HVR_HOOK(glProgramUniform2f),
    HVR_HOOK(glProgramUniform3f),
    HVR_HOOK(glProgramUniform4f),
    HVR_HOOK(glProgramUniform1i),
    HVR_HOOK(glProgramUniform2i),
    HVR_HOOK(glProgramUniform3i),
    HVR_HOOK(glProgramUniform4i),
    HVR_HOOK(glProgramUniform3ui),
    HVR_HOOK(glVertexAttrib2f),
    HVR_HOOK(glVertexAttribI2i),
    HVR_HOOK(glDrawBuffers),
    HVR_HOOK(glDeleteFramebuffers),
    HVR_HOOK(glDeleteBuffers),
    HVR_HOOK(glGenerateMipmap),
    HVR_HOOK(glBlendFuncSeparate),
    HVR_HOOK(glBlendFuncSeparatei),
    HVR_HOOK(glBlendFunci),
    HVR_HOOK(glEnablei),
    HVR_HOOK(glDisablei),
    HVR_HOOK(glFramebufferTexture),
    HVR_HOOK(glFramebufferTexture2D),
    HVR_HOOK(glFramebufferTextureLayer),
    HVR_HOOK(glFramebufferRenderbuffer),
    HVR_HOOK(glNamedFramebufferTexture),
    HVR_HOOK(glNamedFramebufferTextureLayer),
    HVR_HOOK(glNamedFramebufferRenderbuffer),
    HVR_HOOK(glTexStorage2D),
    HVR_HOOK(glTexStorage3D),
    HVR_HOOK(glTextureStorage2D),
    HVR_HOOK(glTexImage3D),
    HVR_HOOK(glRenderbufferStorage),
    HVR_HOOK(glRenderbufferStorageMultisample),
    HVR_HOOK(glNamedRenderbufferStorage),
    HVR_HOOK(glClearBufferiv),
    HVR_HOOK(glClearBufferuiv),
    HVR_HOOK(glClearTexImage),
    HVR_HOOK(glClearTexSubImage),
    HVR_HOOK(glCompileShader),
    HVR_HOOK(glGetShaderiv),
    HVR_HOOK(glGetProgramiv),
    HVR_HOOK(glClientWaitSync),
    HVR_HOOK(glGetBufferSubData),
    HVR_HOOK(glFinish),
    HVR_HOOK(glReadPixels),
    HVR_HOOK(glGetTexImage),
    HVR_HOOK(glTexSubImage2D),
    HVR_HOOK(glTexSubImage3D),
    HVR_HOOK(glCompressedTexSubImage3D),
    HVR_HOOK(glCopyBufferSubData),
    HVR_HOOK(wglSwapIntervalEXT),
};

// GL 1.1 functions we already wrap as exports, in case Hytale also fetches
// them through wglGetProcAddress.
const char* const kExportWrapped[] = {"glClear", "glViewport", "glDrawArrays", "glDrawElements", "glBindTexture",
                                     "glDrawBuffer", "glReadBuffer", "glTexImage2D",
                                     "glDeleteTextures", "glEnable", "glDisable", "glBlendFunc"};

}  // namespace

namespace {

enum Notice : uint32_t { kEndRun, kUniform, kAnyUniform };

// Each guard has its function's name, for the log, and one of the above.
struct GuardNote {
    const char* name;
    Notice what;
};
constexpr uint32_t kMaxGuards = 4096;
GuardNote g_guard_notes[kMaxGuards];

extern "C" void hvr_guard_notice(uint32_t id) {
    if (internal_call()) return;
    const GuardNote& note = g_guard_notes[id];
    if (note.what == kEndRun) stereo::end_run(note.name);
    else stereo::forget_uniforms(note.what == kAnyUniform, note.name);
}

// The guards' code, through two views of the same memory: one to write, one to
// run, so that no memory is ever both.
struct GuardMemory {
    static constexpr DWORD kSize = kMaxGuards * static_cast<DWORD>(kGuardBytes);
    std::mutex mutex;
    uint8_t* write = nullptr;
    uint8_t* run = nullptr;
    size_t used = 0;
    std::map<std::pair<void*, uint32_t>, void*> made;
    std::atomic<bool> failed{false};

    void* make(void* real, Notice what, const char* name) {
        std::lock_guard lock(mutex);
        if (failed) return real;
        if (!write) {
            if (HANDLE memory = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_EXECUTE_READWRITE, 0, kSize, nullptr)) {
                write = static_cast<uint8_t*>(MapViewOfFile(memory, FILE_MAP_WRITE, 0, 0, 0));
                run = static_cast<uint8_t*>(MapViewOfFile(memory, FILE_MAP_READ | FILE_MAP_EXECUTE, 0, 0, 0));
                CloseHandle(memory);
            }
        }
        const auto key = std::make_pair(real, what);
        if (const auto it = made.find(key); it != made.end()) return it->second;
        if (!write || !run || used + kGuardBytes > kSize) {
            failed = true;
            logf("Stereo: can't watch every OpenGL call (error %lu); drawing each thing for both eyes at once",
                 GetLastError());
            return real;
        }
        const auto id = static_cast<uint32_t>(used / kGuardBytes);
        g_guard_notes[id] = {_strdup(name), what};  // as long-lived as the guard
        // Setting a uniform always counts; the rest only while a run is open.
        write_call_guard(write + used, what == kEndRun ? &stereo::run_open : nullptr,
                         reinterpret_cast<const void*>(&hvr_guard_notice), id, real);
        FlushInstructionCache(GetCurrentProcess(), run + used, kGuardBytes);
        void* code = run + used;
        used += kGuardBytes;
        made.emplace(key, code);
        return code;
    }
};
GuardMemory& guard_memory() {
    static GuardMemory* memory = new GuardMemory;  // never freed: Hytale holds pointers into it
    return *memory;
}

bool starts_with(const char* name, const char* with) { return std::strncmp(name, with, std::strlen(with)) == 0; }

// Sets a uniform's value.
bool is_uniform(const char* name) {
    return starts_with(name, "glProgramUniform") ||
           (starts_with(name, "glUniform") && !starts_with(name, "glUniformBlockBinding") &&
            !starts_with(name, "glUniformSubroutines"));
}

// What a function we don't follow means for a run.
Notice notice_for(const char* name) {
    if (is_uniform(name)) return starts_with(name, "glProgram") ? kAnyUniform : kUniform;
    for (const char* other : {"glLinkProgram", "glProgramBinary", "glDeleteProgram"})
        if (starts_with(name, other)) return kAnyUniform;
    // Constant attributes are remembered like uniforms.
    if (starts_with(name, "glVertexAttrib") && !std::strstr(name, "Pointer") && !std::strstr(name, "Divisor") &&
        !std::strstr(name, "Format") && !std::strstr(name, "Binding") && !std::strstr(name, "Array"))
        return kAnyUniform;
    return kEndRun;
}

// Hooks that deal with an open run themselves.
bool minds_runs(const char* name) {
    for (const char* own : {"glBindVertexArray", "glBindBuffer", "glBindBufferBase", "glBindBufferRange",
                            "glDrawArraysInstanced", "glDrawElementsInstanced", "glDrawElementsBaseVertex",
                            "glDrawElementsInstancedBaseVertex", "glDrawRangeElements", "glDrawRangeElementsBaseVertex",
                            "glActiveTexture", "glVertexAttrib2f", "glVertexAttribI2i"})
        if (std::strcmp(own, name) == 0) return true;
    return is_uniform(name);
}


}  // namespace

// Exports we only time: the plain hook table holds them too.
void* timed_export(const char* name, void* real) {
    for (const char* timed : {"glFinish", "glReadPixels", "glGetTexImage", "glTexSubImage2D"}) {
        if (std::strcmp(timed, name) != 0) continue;
        for (const Hook& hook : kHooks) {
            if (std::strcmp(hook.name, name) != 0) continue;
            *hook.real = real;
            return hook.hook;
        }
    }
    return real;
}

void* guard(void* real, const char* name) { return guard_memory().make(real, kEndRun, name); }
bool guards_ready() { return !guard_memory().failed; }

void* hook_for_proc(const char* name, void* real) {
    for (const Hook& hook : kHooks) {
        if (std::strcmp(hook.name, name) != 0) continue;
        if (!*hook.real) {
            *hook.real = real;
        } else if (*hook.real != real) {
            logf("wglGetProcAddress(%s) changed from %p to %p; keeping the first", name, *hook.real, real);
        }
        return minds_runs(name) ? hook.hook : guard_memory().make(hook.hook, notice_for(name), name);
    }
    for (const char* wrapped : kExportWrapped) {
        if (std::strcmp(wrapped, name) == 0) {
            static HMODULE self = [] {
                HMODULE module = nullptr;
                GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                   reinterpret_cast<LPCWSTR>(&hook_for_proc), &module);
                return module;
            }();
            if (void* ours = reinterpret_cast<void*>(GetProcAddress(self, name))) return ours;
        }
    }
    if (std::strcmp(name, "glGetError") == 0) return real;
    return guard_memory().make(real, notice_for(name), name);
}

void set_vsync_override(bool force_off) {
    if (g_force_vsync_off.exchange(force_off) == force_off) return;
    if (!real_wglSwapIntervalEXT) real_wglSwapIntervalEXT = as<PFN_wglSwapIntervalEXT>(real_gl_proc("wglSwapIntervalEXT"));
    if (!real_wglSwapIntervalEXT) return;
    InternalScope scope;
    real_wglSwapIntervalEXT(force_off ? 0 : g_game_interval.load());
    logf("Vsync %s", force_off ? "turned off while VR runs" : "restored to Hytale's setting");
}

}  // namespace hvr
