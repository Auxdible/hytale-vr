#include "sdl_hooks.h"

#include <windows.h>

#include <MinHook.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>

#include "../core/window_fit.h"
#include "log.h"
#include "sdl3_min.h"

namespace hvr::sdl {
namespace {

using sdl3::Event;
using sdl3::Window;

// Hooked
bool (*real_PollEvent)(Event*) = nullptr;
int (*real_PeepEvents)(Event*, int, int, uint32_t, uint32_t) = nullptr;
bool (*real_WaitEventTimeout)(Event*, int32_t) = nullptr;
bool (*real_SetWindowRelativeMouseMode)(Window*, bool) = nullptr;
const bool* (*real_GetKeyboardState)(int*) = nullptr;
uint32_t (*real_GetMouseState)(float*, float*) = nullptr;
uint32_t (*real_GetRelativeMouseState)(float*, float*) = nullptr;
bool (*real_HideCursor)() = nullptr;
bool (*real_GetWindowSizeInPixels)(Window*, int*, int*) = nullptr;
bool (*real_GetWindowSize)(Window*, int*, int*) = nullptr;
float (*real_GetWindowPixelDensity)(Window*) = nullptr;
float (*real_GetWindowDisplayScale)(Window*) = nullptr;

// Called directly
Window* (*fn_GetKeyboardFocus)() = nullptr;
bool (*fn_GetWindowRelativeMouseMode)(Window*) = nullptr;
void (*fn_WarpMouseInWindow)(Window*, float, float) = nullptr;
bool (*fn_GetWindowSize)(Window*, int*, int*) = nullptr;
bool (*fn_GetWindowSizeInPixels)(Window*, int*, int*) = nullptr;
const char* (*fn_GetScancodeName)(int) = nullptr;
bool (*fn_ShowCursor)() = nullptr;
bool (*fn_CursorVisible)() = nullptr;
bool (*fn_PushEvent)(Event*) = nullptr;
uint32_t (*fn_GetWindowID)(Window*) = nullptr;
Window* (*fn_GL_GetCurrentWindow)() = nullptr;
uint64_t (*fn_GetTicksNS)() = nullptr;
uint32_t (*fn_GetKeyFromScancode)(int, uint16_t, bool) = nullptr;

std::atomic<bool> g_installed{false};
std::atomic<void*> g_hwnd{nullptr};
std::atomic<Window*> g_window{nullptr};

std::atomic<bool> g_capture_wanted{false};
std::atomic<bool> g_capture_applied{false};
bool g_saved_relative = false;
bool g_saved_cursor_hidden = false;

std::atomic<int> g_inject_x{0}, g_inject_y{0};
// Keys and buttons we hold through SDL itself (while another window has focus).
std::atomic<bool> g_held_keys[sdl3::SCANCODE_COUNT];
std::atomic<int> g_held_key_count{0};
std::atomic<uint32_t> g_held_buttons{0};
std::atomic<bool> g_keep_focus{false};
std::atomic<bool> g_warp_pending{false};
std::atomic<float> g_warp_x{0}, g_warp_y{0};
// The laser's own mouse position, told to Hytale directly where the Windows
// cursor can't go: something covers the window there, it's off the monitor,
// or another window has focus.
std::atomic<bool> g_pointing{false};
std::atomic<bool> g_laser_on{false};  // the laser is on the screen now
std::atomic<bool> g_point_pending{false};
std::atomic<float> g_point_x{0}, g_point_y{0};

std::atomic<int> g_menu_key{63};
std::atomic<bool> g_menu_key_pressed{false};
std::atomic<bool> g_rebinding{false};
std::atomic<int> g_rebind_result{0};

std::mutex g_input_mutex;
std::vector<MenuInput> g_menu_input;

bool g_zero_keys[sdl3::SCANCODE_COUNT] = {};

// Render scale: Hytale is told its window has this many times the pixels.
std::atomic<float> g_render_scale{1.0f};
// Hytale is told its window is 16:9 (see fit_16_9). It then sees the mouse in
// that window's coordinates, and so does our menu.
std::atomic<bool> g_fit{false};
std::atomic<bool> g_size_event_pending{false};
std::atomic<long long> g_size_queries{0}, g_pixel_queries{0}, g_density_queries{0}, g_display_scale_queries{0};

std::atomic<long long> g_polls{0}, g_peeps{0}, g_waits{0}, g_key_state{0}, g_mouse_state{0}, g_relative_state{0};

Window* window() {
    Window* w = g_window.load();
    if (!w && fn_GetKeyboardFocus) w = fn_GetKeyboardFocus();
    return w;
}

void push_release(uint32_t type, int code) {
    if (!fn_PushEvent) return;
    Event e{};
    e.common.type = type;
    e.common.reserved = sdl3::kOurEvent;
    Window* w = window();
    const uint32_t id = (w && fn_GetWindowID) ? fn_GetWindowID(w) : 0;
    if (type == sdl3::KEY_UP) {
        e.key.windowID = id;
        e.key.scancode = code;
        e.key.down = false;
    } else {
        e.button.windowID = id;
        e.button.button = static_cast<uint8_t>(code);
        e.button.down = false;
    }
    fn_PushEvent(&e);
}

int scaled(int size) { return static_cast<int>(static_cast<float>(size) * g_render_scale.load() + 0.5f); }

WindowSize told(int width, int height) { return g_fit ? fit_16_9(width, height) : WindowSize{width, height}; }

// From the real window to the one Hytale is told about.
void to_told(float* x, float* y) {
    Window* w = g_fit ? window() : nullptr;
    int width = 0, height = 0;
    if (!w || !real_GetWindowSize || !real_GetWindowSize(w, &width, &height)) return;
    const WindowSize size = told(width, height);
    if (x) *x = map_point(*x, width, size.width);
    if (y) *y = map_point(*y, height, size.height);
}

// Where Hytale should think the mouse is.
uint32_t mouse_state(float* x, float* y) {
    const uint32_t buttons = real_GetMouseState ? real_GetMouseState(x, y) : 0;
    if (g_pointing) {
        if (x) *x = g_point_x;
        if (y) *y = g_point_y;
    } else {
        to_told(x, y);
    }
    return buttons;
}

// Tells Hytale its window changed size, so it picks up the scaled pixel size.
void push_size_events() {
    Window* w = window();
    if (!w || !fn_PushEvent || !real_GetWindowSizeInPixels || !fn_GetWindowSize) return;
    int points_w = 0, points_h = 0, pixels_w = 0, pixels_h = 0;
    if (!fn_GetWindowSize(w, &points_w, &points_h) || !real_GetWindowSizeInPixels(w, &pixels_w, &pixels_h)) return;
    const uint32_t id = fn_GetWindowID ? fn_GetWindowID(w) : 0;
    Event e{};
    e.window.type = sdl3::WINDOW_RESIZED;
    e.window.reserved = sdl3::kOurEvent;
    e.window.timestamp = fn_GetTicksNS ? fn_GetTicksNS() : 0;
    e.window.windowID = id;
    const WindowSize points = told(points_w, points_h), pixels = told(pixels_w, pixels_h);
    e.window.data1 = points.width;
    e.window.data2 = points.height;
    fn_PushEvent(&e);
    e.window.type = sdl3::WINDOW_PIXEL_SIZE_CHANGED;
    e.window.data1 = scaled(pixels.width);
    e.window.data2 = scaled(pixels.height);
    fn_PushEvent(&e);
    logf("Told Hytale its window is %dx%d pixels (really %dx%d)", e.window.data1, e.window.data2, pixels_w, pixels_h);
}

// Runs on SDL's thread from inside the event hooks.
void apply_pending() {
    const bool wanted = g_capture_wanted.load();
    if (wanted != g_capture_applied.load()) {
        Window* w = window();
        if (wanted) {
            g_saved_relative = w && fn_GetWindowRelativeMouseMode && fn_GetWindowRelativeMouseMode(w);
            g_saved_cursor_hidden = fn_CursorVisible && !fn_CursorVisible();
            // Let go of anything the game thinks is held, before the menu swallows the key-up.
            int count = 0;
            const bool* keys = real_GetKeyboardState ? real_GetKeyboardState(&count) : nullptr;
            for (int i = 0; keys && i < count && i < sdl3::SCANCODE_COUNT; ++i)
                if (keys[i]) push_release(sdl3::KEY_UP, i);
            push_release(sdl3::MOUSE_BUTTON_UP, sdl3::BUTTON_LEFT);
            push_release(sdl3::MOUSE_BUTTON_UP, sdl3::BUTTON_RIGHT);
            if (w && real_SetWindowRelativeMouseMode) real_SetWindowRelativeMouseMode(w, false);
            if (fn_ShowCursor) fn_ShowCursor();
            g_capture_applied = true;
        } else {
            g_capture_applied = false;
            if (w && real_SetWindowRelativeMouseMode) real_SetWindowRelativeMouseMode(w, g_saved_relative);
            if (g_saved_cursor_hidden && !g_saved_relative && real_HideCursor) real_HideCursor();
        }
    }
    if (g_size_event_pending.exchange(false)) push_size_events();
    if (g_warp_pending.exchange(false)) {
        Window* w = window();
        int width = 0, height = 0;
        if (w && fn_WarpMouseInWindow && fn_GetWindowSize(w, &width, &height)) {
            const WindowSize size = told(width, height);
            fn_WarpMouseInWindow(w, map_point(g_warp_x, size.width, width), map_point(g_warp_y, size.height, height));
        }
    }
    if (g_point_pending.exchange(false) && fn_PushEvent) {
        Window* w = window();
        static float last_x = 0, last_y = 0;
        Event e{};
        e.motion.type = sdl3::MOUSE_MOTION;
        e.motion.reserved = sdl3::kPointerEvent;
        e.motion.timestamp = fn_GetTicksNS ? fn_GetTicksNS() : 0;
        e.motion.windowID = (w && fn_GetWindowID) ? fn_GetWindowID(w) : 0;
        e.motion.state = g_held_buttons;
        e.motion.x = g_point_x;
        e.motion.y = g_point_y;
        e.motion.xrel = e.motion.x - last_x;
        e.motion.yrel = e.motion.y - last_y;
        last_x = e.motion.x;
        last_y = e.motion.y;
        fn_PushEvent(&e);
    }
}

void record(const MenuInput& input) {
    std::lock_guard lock(g_input_mutex);
    if (g_menu_input.size() < 512) g_menu_input.push_back(input);
}

// Returns true when the game should see the event.
bool pass(Event& e) {
    if (e.common.reserved == sdl3::kOurEvent) return true;
    const uint32_t type = e.type;
    // In the headset, Hytale keeps playing when you tab out on the desktop.
    if (g_keep_focus && (type == sdl3::WINDOW_FOCUS_LOST || type == sdl3::WINDOW_MOUSE_LEAVE)) return false;
    if (type == sdl3::WINDOW_RESIZED || type == sdl3::WINDOW_PIXEL_SIZE_CHANGED) {
        const WindowSize size = told(e.window.data1, e.window.data2);
        const bool pixels = type == sdl3::WINDOW_PIXEL_SIZE_CHANGED;
        e.window.data1 = pixels ? scaled(size.width) : size.width;
        e.window.data2 = pixels ? scaled(size.height) : size.height;
        return true;
    }
    if (e.common.reserved != sdl3::kPointerEvent) {
        if (type == sdl3::MOUSE_MOTION) {
            // The laser has the mouse while it's on the screen; after that, moving the real one takes it back.
            if (g_pointing && g_laser_on) return false;
            g_pointing = false;
            to_told(&e.motion.x, &e.motion.y);
        } else if (type == sdl3::MOUSE_BUTTON_DOWN || type == sdl3::MOUSE_BUTTON_UP) {
            to_told(&e.button.x, &e.button.y);
        } else if (type == sdl3::MOUSE_WHEEL) {
            to_told(&e.wheel.mouse_x, &e.wheel.mouse_y);
        }
    }
    if (type == sdl3::KEY_DOWN || type == sdl3::KEY_UP) {
        const int scancode = e.key.scancode;
        if (g_rebinding && type == sdl3::KEY_DOWN && !e.key.repeat) {
            g_rebind_result = scancode == 41 ? -1 : scancode;
            g_rebinding = false;
            return false;
        }
        if (scancode == g_menu_key) {
            if (type == sdl3::KEY_DOWN && !e.key.repeat) g_menu_key_pressed = true;
            return false;
        }
    }
    if (!g_capture_applied) return true;
    switch (type) {
        case sdl3::MOUSE_MOTION:
            record({MenuInput::Motion, e.motion.x, e.motion.y});
            return false;
        case sdl3::MOUSE_BUTTON_DOWN:
        case sdl3::MOUSE_BUTTON_UP: {
            MenuInput input{MenuInput::Button, e.button.x, e.button.y};
            input.button = e.button.button;
            input.down = type == sdl3::MOUSE_BUTTON_DOWN;
            record(input);
            return false;
        }
        case sdl3::MOUSE_WHEEL: {
            const float flip = e.wheel.direction == 1 ? -1.0f : 1.0f;
            record({MenuInput::Wheel, e.wheel.x * flip, e.wheel.y * flip});
            return false;
        }
        case sdl3::KEY_DOWN:
        case sdl3::KEY_UP: {
            MenuInput input{MenuInput::Key};
            input.scancode = e.key.scancode;
            input.down = type == sdl3::KEY_DOWN;
            record(input);
            return false;
        }
        case sdl3::TEXT_EDITING:
        case sdl3::TEXT_INPUT:
            return false;
        default:
            return true;
    }
}

// Motion we owe Hytale's camera, as one relative mouse event.
bool take_injected_motion(Event* e) {
    if (g_capture_applied) return false;
    const int x = g_inject_x.exchange(0), y = g_inject_y.exchange(0);
    if (x == 0 && y == 0) return false;
    std::memset(e, 0, sizeof(*e));
    e->motion.type = sdl3::MOUSE_MOTION;
    e->motion.reserved = sdl3::kOurEvent;
    Window* w = window();
    e->motion.windowID = (w && fn_GetWindowID) ? fn_GetWindowID(w) : 0;
    e->motion.timestamp = fn_GetTicksNS ? fn_GetTicksNS() : 0;
    // Absolute position too, for games that measure motion from the cursor.
    float mx = 0, my = 0;
    mouse_state(&mx, &my);
    e->motion.x = mx + static_cast<float>(x);
    e->motion.y = my + static_cast<float>(y);
    e->motion.xrel = static_cast<float>(x);
    e->motion.yrel = static_cast<float>(y);
    return true;
}

bool hook_PollEvent(Event* e) {
    ++g_polls;
    apply_pending();
    if (!e) return real_PollEvent(e) || g_inject_x.load() != 0 || g_inject_y.load() != 0;
    while (real_PollEvent(e)) {
        if (pass(*e)) return true;
    }
    return take_injected_motion(e);
}

int hook_PeepEvents(Event* events, int count, int action, uint32_t min_type, uint32_t max_type) {
    ++g_peeps;
    apply_pending();
    const int got = real_PeepEvents(events, count, action, min_type, max_type);
    if (action != sdl3::GETEVENT || !events || got <= 0) return got;
    int kept = 0;
    for (int i = 0; i < got; ++i)
        if (pass(events[i])) events[kept++] = events[i];
    return kept;
}

bool hook_WaitEventTimeout(Event* e, int32_t timeout) {
    ++g_waits;
    apply_pending();
    if (!e) return real_WaitEventTimeout(e, timeout);
    if (!real_WaitEventTimeout(e, timeout)) return false;
    if (pass(*e)) return true;
    // Swallowed: report any other pending event, or a timeout.
    return hook_PollEvent(e);
}

bool hook_SetWindowRelativeMouseMode(Window* w, bool enabled) {
    if (g_capture_applied) {
        g_saved_relative = enabled;
        return true;
    }
    return real_SetWindowRelativeMouseMode(w, enabled);
}

const bool* hook_GetKeyboardState(int* count) {
    ++g_key_state;
    const bool* keys = real_GetKeyboardState(count);
    if (g_capture_applied) return g_zero_keys;
    if (g_held_key_count.load() <= 0 || !keys) return keys;
    static bool merged[sdl3::SCANCODE_COUNT];
    const int n = std::min(count ? *count : sdl3::SCANCODE_COUNT, sdl3::SCANCODE_COUNT);
    for (int i = 0; i < n; ++i) merged[i] = keys[i] || g_held_keys[i].load(std::memory_order_relaxed);
    return merged;
}

uint32_t hook_GetMouseState(float* x, float* y) {
    ++g_mouse_state;
    const uint32_t buttons = mouse_state(x, y);
    return g_capture_applied ? 0 : buttons | g_held_buttons.load();
}

uint32_t hook_GetRelativeMouseState(float* x, float* y) {
    ++g_relative_state;
    const uint32_t buttons = real_GetRelativeMouseState(x, y);
    if (!g_capture_applied) return buttons | g_held_buttons.load();
    if (x) *x = 0;
    if (y) *y = 0;
    return 0;
}

bool hook_HideCursor() {
    if (g_capture_applied) {
        g_saved_cursor_hidden = true;
        return true;
    }
    return real_HideCursor();
}

// Replaces a real size with the one Hytale is told. Either side may be null.
void tell_size(Window* w, int* width, int* height, bool (*real)(Window*, int*, int*), bool pixels) {
    int real_w = 0, real_h = 0;
    if (!real(w, &real_w, &real_h)) return;
    const WindowSize size = told(real_w, real_h);
    if (width) *width = pixels ? scaled(size.width) : size.width;
    if (height) *height = pixels ? scaled(size.height) : size.height;
}

bool hook_GetWindowSizeInPixels(Window* w, int* width, int* height) {
    ++g_pixel_queries;
    const bool ok = real_GetWindowSizeInPixels(w, width, height);
    if (ok) tell_size(w, width, height, real_GetWindowSizeInPixels, true);
    return ok;
}

bool hook_GetWindowSize(Window* w, int* width, int* height) {
    ++g_size_queries;
    const bool ok = real_GetWindowSize(w, width, height);
    if (ok) tell_size(w, width, height, real_GetWindowSize, false);
    return ok;
}

float hook_GetWindowPixelDensity(Window* w) {
    ++g_density_queries;
    return real_GetWindowPixelDensity(w) * g_render_scale.load();
}

float hook_GetWindowDisplayScale(Window* w) {
    ++g_display_scale_queries;
    return real_GetWindowDisplayScale(w) * g_render_scale.load();
}

template <typename F>
bool find(HMODULE module, const char* name, F& out) {
    out = reinterpret_cast<F>(GetProcAddress(module, name));
    if (!out) logf("SDL3 has no %s", name);
    return out != nullptr;
}

template <typename F>
bool hook(HMODULE module, const char* name, F detour, F& real) {
    void* target = reinterpret_cast<void*>(GetProcAddress(module, name));
    if (!target) {
        logf("SDL3 has no %s", name);
        return false;
    }
    if (MH_CreateHook(target, reinterpret_cast<void*>(detour), reinterpret_cast<void**>(&real)) != MH_OK) {
        logf("Could not hook %s", name);
        return false;
    }
    return true;
}

}  // namespace

bool install() {
    static std::atomic<bool> attempted{false};
    if (g_installed) return true;
    HMODULE module = GetModuleHandleW(L"SDL3.dll");
    if (!module || attempted.exchange(true)) return false;
    bool ok = true;
    ok &= find(module, "SDL_GetKeyboardFocus", fn_GetKeyboardFocus);
    ok &= find(module, "SDL_GetWindowRelativeMouseMode", fn_GetWindowRelativeMouseMode);
    ok &= find(module, "SDL_WarpMouseInWindow", fn_WarpMouseInWindow);
    ok &= find(module, "SDL_GetWindowSize", fn_GetWindowSize);
    ok &= find(module, "SDL_GetWindowSizeInPixels", fn_GetWindowSizeInPixels);
    ok &= find(module, "SDL_GetScancodeName", fn_GetScancodeName);
    ok &= find(module, "SDL_ShowCursor", fn_ShowCursor);
    ok &= find(module, "SDL_CursorVisible", fn_CursorVisible);
    ok &= find(module, "SDL_PushEvent", fn_PushEvent);
    ok &= find(module, "SDL_GetWindowID", fn_GetWindowID);
    ok &= find(module, "SDL_GL_GetCurrentWindow", fn_GL_GetCurrentWindow);
    fn_GetTicksNS = reinterpret_cast<uint64_t (*)()>(GetProcAddress(module, "SDL_GetTicksNS"));
    fn_GetKeyFromScancode =
        reinterpret_cast<uint32_t (*)(int, uint16_t, bool)>(GetProcAddress(module, "SDL_GetKeyFromScancode"));
    if (!ok) {
        logf("SDL3 is missing functions; the VR menu can't take input");
        return false;
    }
    const MH_STATUS init = MH_Initialize();
    if (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) {
        logf("MinHook failed to start (%d)", static_cast<int>(init));
        return false;
    }
    ok &= hook(module, "SDL_PollEvent", &hook_PollEvent, real_PollEvent);
    ok &= hook(module, "SDL_PeepEvents", &hook_PeepEvents, real_PeepEvents);
    ok &= hook(module, "SDL_WaitEventTimeout", &hook_WaitEventTimeout, real_WaitEventTimeout);
    ok &= hook(module, "SDL_SetWindowRelativeMouseMode", &hook_SetWindowRelativeMouseMode, real_SetWindowRelativeMouseMode);
    ok &= hook(module, "SDL_GetKeyboardState", &hook_GetKeyboardState, real_GetKeyboardState);
    ok &= hook(module, "SDL_GetMouseState", &hook_GetMouseState, real_GetMouseState);
    ok &= hook(module, "SDL_GetRelativeMouseState", &hook_GetRelativeMouseState, real_GetRelativeMouseState);
    ok &= hook(module, "SDL_HideCursor", &hook_HideCursor, real_HideCursor);
    ok &= hook(module, "SDL_GetWindowSizeInPixels", &hook_GetWindowSizeInPixels, real_GetWindowSizeInPixels);
    ok &= hook(module, "SDL_GetWindowSize", &hook_GetWindowSize, real_GetWindowSize);
    // Only for the render scale; fine without them.
    if (!hook(module, "SDL_GetWindowPixelDensity", &hook_GetWindowPixelDensity, real_GetWindowPixelDensity))
        real_GetWindowPixelDensity = nullptr;
    if (!hook(module, "SDL_GetWindowDisplayScale", &hook_GetWindowDisplayScale, real_GetWindowDisplayScale))
        real_GetWindowDisplayScale = nullptr;
    if (!ok) {
        MH_RemoveHook(MH_ALL_HOOKS);
        logf("SDL3 hooks were not installed; the VR menu can't take input");
        return false;
    }
    if (MH_EnableHook(MH_ALL_HOOKS) != MH_OK) {
        logf("SDL3 hooks could not be enabled");
        return false;
    }
    // Our own size queries skip the scaling.
    fn_GetWindowSize = real_GetWindowSize;
    fn_GetWindowSizeInPixels = real_GetWindowSizeInPixels;
    g_installed = true;
    logf("SDL3 input hooks installed");
    return true;
}

bool installed() { return g_installed; }

void set_window(void* hwnd) {
    g_hwnd = hwnd;
    if (!g_installed || g_window.load()) return;
    // The window whose GL context is presenting right now.
    Window* w = fn_GL_GetCurrentWindow ? fn_GL_GetCurrentWindow() : nullptr;
    if (w) g_window = w;
}

void* hwnd() { return g_hwnd; }

void set_capture(bool on) { g_capture_wanted = on; }
bool capture_active() { return g_capture_applied; }

std::vector<MenuInput> take_menu_input() {
    std::lock_guard lock(g_input_mutex);
    std::vector<MenuInput> out;
    out.swap(g_menu_input);
    return out;
}

bool take_menu_key_press() { return g_menu_key_pressed.exchange(false); }
void set_menu_key(int scancode) { g_menu_key = scancode; }

void begin_rebind() {
    g_rebind_result = 0;
    g_rebinding = true;
}
bool rebinding() { return g_rebinding; }
int take_rebind_result() { return g_rebind_result.exchange(0); }

bool game_wants_relative_mouse() {
    if (g_capture_applied) return g_saved_relative;
    Window* w = window();
    return w && fn_GetWindowRelativeMouseMode && fn_GetWindowRelativeMouseMode(w);
}

bool game_mouse_look() {
    if (game_wants_relative_mouse()) return true;
    if (g_capture_applied) return g_saved_cursor_hidden;
    if (fn_CursorVisible && !fn_CursorVisible()) return true;
    CURSORINFO info{};
    info.cbSize = sizeof(info);
    if (GetCursorInfo(&info) && !(info.flags & CURSOR_SHOWING) && GetForegroundWindow() == static_cast<HWND>(g_hwnd.load()))
        return true;
    return false;
}

bool window_size(int& points_w, int& points_h, int& pixels_w, int& pixels_h) {
    Window* w = window();
    if (!w || !fn_GetWindowSize || !fn_GetWindowSizeInPixels) return false;
    return fn_GetWindowSize(w, &points_w, &points_h) && fn_GetWindowSizeInPixels(w, &pixels_w, &pixels_h) &&
           points_w > 0 && points_h > 0;
}

void set_told_size(float scale, bool fit) {
    if (!g_installed) return;
    const bool scale_changed = g_render_scale.exchange(scale) != scale, fit_changed = g_fit.exchange(fit) != fit;
    if (scale_changed || fit_changed) g_size_event_pending = true;
}

void inject_mouse_motion(int dx, int dy) {
    if (dx) g_inject_x += dx;
    if (dy) g_inject_y += dy;
}

bool inject_key(int scancode, bool down) {
    if (!g_installed || !fn_PushEvent || scancode <= 0 || scancode >= sdl3::SCANCODE_COUNT) return false;
    if (g_held_keys[scancode].exchange(down) != down) g_held_key_count += down ? 1 : -1;
    Event e{};
    e.key.type = down ? sdl3::KEY_DOWN : sdl3::KEY_UP;
    e.key.reserved = sdl3::kOurEvent;
    e.key.timestamp = fn_GetTicksNS ? fn_GetTicksNS() : 0;
    Window* w = window();
    e.key.windowID = (w && fn_GetWindowID) ? fn_GetWindowID(w) : 0;
    e.key.scancode = scancode;
    e.key.key = fn_GetKeyFromScancode ? fn_GetKeyFromScancode(scancode, 0, true) : 0;
    e.key.down = down;
    return fn_PushEvent(&e);
}

bool inject_text(const std::string& text) {
    // The event only points at its text, so that has to stay put until Hytale
    // has read it: a ring long enough that an unread one isn't written over.
    static char ring[256][32];
    static unsigned next = 0;
    if (!g_installed || !fn_PushEvent || text.empty() || text.size() >= sizeof(ring[0])) return false;
    char* kept = ring[next++ % 256];
    std::memcpy(kept, text.c_str(), text.size() + 1);
    Event e{};
    e.text.type = sdl3::TEXT_INPUT;
    e.text.reserved = sdl3::kOurEvent;
    e.text.timestamp = fn_GetTicksNS ? fn_GetTicksNS() : 0;
    Window* w = window();
    e.text.windowID = (w && fn_GetWindowID) ? fn_GetWindowID(w) : 0;
    e.text.text = kept;
    return fn_PushEvent(&e);
}

bool inject_button(int button, bool down) {
    if (!g_installed || !fn_PushEvent || button < 1 || button > 5) return false;
    const uint32_t mask = 1u << (button - 1);
    if (down) g_held_buttons |= mask;
    else g_held_buttons &= ~mask;
    Event e{};
    e.button.type = down ? sdl3::MOUSE_BUTTON_DOWN : sdl3::MOUSE_BUTTON_UP;
    e.button.reserved = sdl3::kPointerEvent;
    e.button.timestamp = fn_GetTicksNS ? fn_GetTicksNS() : 0;
    Window* w = window();
    e.button.windowID = (w && fn_GetWindowID) ? fn_GetWindowID(w) : 0;
    e.button.button = static_cast<uint8_t>(button);
    e.button.down = down;
    e.button.clicks = 1;
    mouse_state(&e.button.x, &e.button.y);
    return fn_PushEvent(&e);
}

bool inject_wheel(int clicks) {
    if (!g_installed || !fn_PushEvent || clicks == 0) return false;
    Event e{};
    e.wheel.type = sdl3::MOUSE_WHEEL;
    e.wheel.reserved = sdl3::kPointerEvent;
    e.wheel.timestamp = fn_GetTicksNS ? fn_GetTicksNS() : 0;
    Window* w = window();
    e.wheel.windowID = (w && fn_GetWindowID) ? fn_GetWindowID(w) : 0;
    e.wheel.y = static_cast<float>(clicks);
    e.wheel.integer_y = clicks;
    mouse_state(&e.wheel.mouse_x, &e.wheel.mouse_y);
    return fn_PushEvent(&e);
}

void set_keep_focus(bool on) { g_keep_focus = on; }

void warp_mouse(float x, float y) {
    stop_pointing();
    g_warp_x = x;
    g_warp_y = y;
    g_warp_pending = true;
}

void point_mouse(float x, float y) {
    g_point_x = x;
    g_point_y = y;
    g_laser_on = true;
    g_pointing = true;
    g_point_pending = true;
}

void laser_off() { g_laser_on = false; }

void stop_pointing() {
    g_laser_on = false;
    g_point_pending = false;
    g_pointing = false;
}

bool pointing() { return g_pointing; }

std::string scancode_name(int scancode) {
    const char* name = fn_GetScancodeName ? fn_GetScancodeName(scancode) : nullptr;
    if (name && *name) return name;
    return "Key " + std::to_string(scancode);
}

std::string usage_summary() {
    char text[384];
    snprintf(text, sizeof(text), "PollEvent %lld, PeepEvents %lld, WaitEventTimeout %lld, GetKeyboardState %lld, "
             "GetMouseState %lld, GetRelativeMouseState %lld, GetWindowSize %lld, GetWindowSizeInPixels %lld, "
             "GetWindowPixelDensity %lld, GetWindowDisplayScale %lld", g_polls.load(), g_peeps.load(), g_waits.load(),
             g_key_state.load(), g_mouse_state.load(), g_relative_state.load(), g_size_queries.load(),
             g_pixel_queries.load(), g_density_queries.load(), g_display_scale_queries.load());
    return text;
}

}  // namespace hvr::sdl
