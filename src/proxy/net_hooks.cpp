#include "net_hooks.h"

#include <windows.h>

#include <atomic>
#include <string>

#include <MinHook.h>

#include "log.h"

namespace hvr::net {
namespace {

// quiche.h, which Hytale calls through its quiche.dll.
struct quiche_conn;
using StreamSend = int64_t (*)(quiche_conn*, uint64_t stream, const uint8_t* data, size_t size, bool end, uint64_t* error);
using StreamRecv = int64_t (*)(quiche_conn*, uint64_t stream, uint8_t* data, size_t size, bool* end, uint64_t* error);
using StreamRoom = int64_t (*)(const quiche_conn*, uint64_t stream);
using Send = int64_t (*)(quiche_conn*, uint8_t* data, size_t size, void* info);
using Free = void (*)(quiche_conn*);

StreamSend real_stream_send = nullptr;
StreamRecv real_stream_recv = nullptr;
StreamRoom fn_stream_room = nullptr;
Send real_send = nullptr;
Free real_free = nullptr;
// All of them are in place; with one missing, none does anything.
std::atomic<bool> g_listening{false};

int64_t hook_stream_send(quiche_conn* connection, uint64_t stream, const uint8_t* data, size_t size, bool end,
                         uint64_t* error) {
    const int64_t went = real_stream_send(connection, stream, data, size, end, error);
    if (g_listening) link().sent(connection, stream, data, went);
    return went;
}

int64_t hook_stream_recv(quiche_conn* connection, uint64_t stream, uint8_t* data, size_t size, bool* end,
                         uint64_t* error) {
    const int64_t came = real_stream_recv(connection, stream, data, size, end, error);
    if (g_listening) link().received(connection, stream, data, came, GetTickCount64());
    return came;
}

// Whoever makes a datagram has the connection to themselves, so ours can go in here.
int64_t hook_send(quiche_conn* connection, uint8_t* data, size_t size, void* info) {
    if (g_listening)
        link().before_send(
            connection, [&] { return fn_stream_room(connection, GameLink::kGameStream); },
            [&](const uint8_t* packet, size_t length) {
                uint64_t error = 0;
                return real_stream_send(connection, GameLink::kGameStream, packet, length, false, &error);
            });
    return real_send(connection, data, size, info);
}

void hook_free(quiche_conn* connection) {
    if (g_listening) link().closed(connection);
    real_free(connection);
}

template <typename F>
bool hook(HMODULE module, const char* name, F detour, F& real) {
    void* target = reinterpret_cast<void*>(GetProcAddress(module, name));
    return target && MH_CreateHook(target, reinterpret_cast<void*>(detour), reinterpret_cast<void**>(&real)) == MH_OK &&
           MH_QueueEnableHook(target) == MH_OK;
}

}  // namespace

GameLink& link() {
    static GameLink* const link = new GameLink;  // never torn down inside DllMain
    return *link;
}

void install() {
    static bool attempted = false;
    if (attempted) return;
    attempted = true;
    // Hytale loads it when it first connects. By then we have to be there, so
    // load the same file now.
    wchar_t path[MAX_PATH]{};
    const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) return;
    std::wstring dll(path, length);
    dll = dll.substr(0, dll.find_last_of(L"\\/") + 1) + L"quiche.dll";
    HMODULE module = LoadLibraryExW(dll.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!module) {
        logf("No quiche.dll: VR features work only in worlds on this PC");
        return;
    }
    const MH_STATUS init = MH_Initialize();
    if (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) {
        logf("MinHook failed to start (%d)", static_cast<int>(init));
        return;
    }
    fn_stream_room = reinterpret_cast<StreamRoom>(GetProcAddress(module, "quiche_conn_stream_capacity"));
    const bool ok = fn_stream_room && hook(module, "quiche_conn_stream_send", &hook_stream_send, real_stream_send) &&
                    hook(module, "quiche_conn_stream_recv", &hook_stream_recv, real_stream_recv) &&
                    hook(module, "quiche_conn_send", &hook_send, real_send) &&
                    hook(module, "quiche_conn_free", &hook_free, real_free);
    if (!ok || MH_ApplyQueued() != MH_OK) {
        logf("Could not listen in on quiche.dll: VR features work only in worlds on this PC");
        return;
    }
    g_listening = true;
    logf("Ready for VR in other people's worlds");
}

}  // namespace hvr::net
