#include "gaze_cull.h"

#include <windows.h>

#include <MinHook.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "../core/gaze_cull.h"
#include "log.h"

namespace hvr::gaze_cull {
namespace {

// How Hytale passes the six sides to fill in.
struct Sides {
    float (*at)[4];
    int32_t count;
};

// The start of the function: its first side is the last column plus the third.
constexpr uint8_t kStart[] = {0x41, 0x56, 0x57, 0x56, 0x55, 0x53, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0x02,
                              0x8b, 0x52, 0x08, 0x85, 0xd2, 0x0f, 0x84, 0xfa, 0x01, 0x00, 0x00, 0xf3, 0x0f,
                              0x10, 0x41, 0x0c, 0xf3, 0x0f, 0x58, 0x41, 0x08, 0xf3, 0x0f, 0x10, 0x49, 0x1c,
                              0xf3, 0x0f, 0x58, 0x49, 0x18, 0x66, 0x0f, 0x3a, 0x21, 0xc1, 0x10};

struct Gaze {
    bool on = false;
    Mat4 head;
    float scale_x = 0, scale_y = 0;
};
// Written once a frame, read on whichever thread Hytale culls: the one in use
// is never the one being written.
Gaze g_gaze[4];
std::atomic<int> g_current{0};
std::atomic<int> g_turned{0};
bool g_installed = false;

// Runs in the middle of Hytale's own code, which .NET compiled: it must stay
// short, take no locks and never call back into Hytale (its garbage collector
// can't walk past our frame). So it does all of the function's work itself.
void sides_of_view(const float* matrix, const Sides* sides) {
    if (sides->count < 6) return;
    Mat4 m;
    std::memcpy(m.m, matrix, sizeof(m.m));
    const Gaze& gaze = g_gaze[g_current.load(std::memory_order_acquire)];
    if (gaze.on) {
        const CameraFacing facing = camera_facing(m);
        // The main camera, by how wide it sees (sprinting widens it a little).
        if (facing.ok && std::fabs(facing.scale_x / gaze.scale_x - 1) < 0.15 &&
            std::fabs(facing.scale_y / gaze.scale_y - 1) < 0.15) {
            m = face_like_head(m, facing, gaze.head);
            g_turned.fetch_add(1, std::memory_order_relaxed);
        }
    }
    view_sides(m, sides->at);
}

uint8_t* find_start() {
    auto* base = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
    uint8_t* found = nullptr;
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
        if (!(section->Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
        uint8_t* at = base + section->VirtualAddress;
        uint8_t* const end = at + section->Misc.VirtualSize;
        while (at + sizeof(kStart) <= end) {
            at = static_cast<uint8_t*>(std::memchr(at, kStart[0], static_cast<size_t>(end - at) - sizeof(kStart) + 1));
            if (!at) break;
            if (std::memcmp(at, kStart, sizeof(kStart)) == 0) {
                if (found) return nullptr;  // two that look alike: leave both
                found = at;
            }
            ++at;
        }
    }
    return found;
}

}  // namespace

void install() {
    static bool tried = false;
    if (tried) return;
    tried = true;
    uint8_t* const target = find_start();
    if (!target) {
        logf("View: didn't find how Hytale picks what to draw; your view is filled in while you attack instead");
        return;
    }
    const MH_STATUS init = MH_Initialize();
    void* original = nullptr;  // never called, see sides_of_view
    if ((init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) ||
        MH_CreateHook(target, reinterpret_cast<void*>(&sides_of_view), &original) != MH_OK ||
        MH_EnableHook(target) != MH_OK) {
        logf("View: couldn't change how Hytale picks what to draw");
        return;
    }
    g_installed = true;
    logf("View: Hytale draws what's where you look, also while you attack something else");
}

bool installed() { return g_installed; }

void set(bool on, const Mat4& head, const Mat4& camera_projection) {
    if (!g_installed) return;
    const int next = (g_current.load(std::memory_order_relaxed) + 1) % 4;
    Gaze& gaze = g_gaze[next];
    gaze.head = head;
    gaze.scale_x = std::fabs(camera_projection.at(0, 0));
    gaze.scale_y = std::fabs(camera_projection.at(1, 1));
    gaze.on = on && gaze.scale_x > 0.05f && gaze.scale_y > 0.05f;
    g_current.store(next, std::memory_order_release);
}

int take_turned() { return g_turned.exchange(0, std::memory_order_relaxed); }

}  // namespace hvr::gaze_cull
