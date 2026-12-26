// Runs one of Hytale's draw calls once per eye when stereo is on.
#pragma once

#include <windows.h>

#include "internal.h"
#include "stereo.h"

namespace hvr {

template <typename Draw>
inline void stereo_draw(GLenum mode, GLsizei count, Draw&& draw, const stereo::DrawElements& elements = {},
                        const BatchedDraw& batched = {}) {
    if (internal_call()) {
        draw();
        return;
    }
    if (stereo::run_open) {
        if (stereo::run_draw(mode, batched)) {
            LARGE_INTEGER start, end;
            QueryPerformanceCounter(&start);
            draw();
            QueryPerformanceCounter(&end);
            stereo::add_draw_time(end.QuadPart - start.QuadPart);
            return;
        }
        stereo::end_run("another kind of draw");
    }
    if (!stereo::active()) {
        stereo::settle();
        draw();
        return;
    }
    // Time spent here while stereo is on goes in the log's frame stats.
    LARGE_INTEGER start, end;
    QueryPerformanceCounter(&start);
    const bool moved = stereo::move_first_person(count, elements);
    if (stereo::skip_draw(mode)) {
    } else if (stereo::draw_begin(mode, count)) {
        draw();
        if (moved || !stereo::start_run(mode, batched)) {
            for (bool more = stereo::draw_second(mode, count, elements); more; more = stereo::draw_more()) draw();
            stereo::draw_finish();
        }
    } else {
        stereo::settle();
        draw();
        stereo::restore_culling();
    }
    if (moved) stereo::restore_first_person();
    QueryPerformanceCounter(&end);
    stereo::add_draw_time(end.QuadPart - start.QuadPart);
}

}  // namespace hvr
