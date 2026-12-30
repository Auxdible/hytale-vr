// Takes health bars and damage numbers out of Hytale's HUD and draws them over
// the mobs they belong to, once per eye (see core/world_ui.h). Everything here
// runs on the render thread, except the buffer hooks.
#pragma once

#include "../core/world_ui.h"
#include "gl_api.h"

namespace hvr::world_ui {

// Copies of what Hytale puts in the two buffers this reads: the HUD's vertices
// and the bodies' places. Reading them back would wait for the graphics card.
void on_buffer_data(GLuint buffer, GLsizeiptr size, const void* data);
void on_buffer_sub_data(GLuint buffer, GLintptr offset, GLsizeiptr size, const void* data);
void on_map(GLuint buffer, GLintptr offset, GLsizeiptr length, void* pointer);
void on_unmap(GLuint buffer);  // before the real one
void on_delete_buffers(GLsizei count, const GLuint* buffers);
void on_tex_buffer(GLuint texture, GLuint buffer);
void on_texture_change(GLuint texture);  // resized or deleted

// Hytale's bodies: each draw picks its place in the buffer by a number, set as
// the uniform uDrawId.
void on_draw_id(int frame, GLint id);
// The buffer texture this frame's draws read bodies from.
void on_bodies(int frame, GLuint texture);
// The boat under Hytale's camera among those drawn that frame: its matrix,
// from model units to blocks from that camera.
bool find_boat(int frame, Mat4& body);

struct HudDraw {
    int frame = 0;
    GLuint program = 0;
    GLint vao = 0;
    GLuint array_buffer = 0;  // Hytale's GL_ARRAY_BUFFER, to put back
    const GLuint* tex2d = nullptr;        // by unit
    const GLuint* tex2d_array = nullptr;
    int units = 0;
    GLsizei count = 0;
    GLenum type = 0;
    const void* indices = nullptr;
    int width = 0, height = 0;  // the window's, in pixels
    GLint matrix_location = -1;
    Mat4 matrix;                // Hytale's for its UI
    Mat4 projection, view;      // Hytale's camera
    Mat4 eye_from_mono[2];
    GLuint eye_fbo[2] = {};
    GLuint hud_fbo = 0;
};
// Looks for health bars and damage numbers in a draw of the HUD. Returns false,
// having changed nothing, when there are none; else fill it in with draw below.
bool find(const HudDraw& draw);
// Draws what find found into each eye. The caller sets the blending.
void draw_in_eyes(const HudDraw& draw);
// Then the rest of the HUD's draw, into the HUD's own target.
void draw_rest(const HudDraw& draw);

}  // namespace hvr::world_ui
