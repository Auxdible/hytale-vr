// Puts a few instructions in front of a function whose arguments we don't know:
// if a flag is up, they call `notice(id)` first, then go on to the function
// with its arguments untouched. This is how a run of draws (draw_batch.h) ends
// before Hytale calls anything that could change what the draws look like,
// including OpenGL functions we have never heard of.
//
// Windows x64 calling convention: arguments in rcx, rdx, r8, r9 and xmm0-3,
// the rest on the stack, where they stay as they are.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>

namespace hvr {

constexpr size_t kGuardBytes = 160;

// Writes the code to `out` (at least kGuardBytes, executable later). With no
// flag, notice is called every time.
inline size_t write_call_guard(uint8_t* out, const volatile int32_t* flag, const void* notice, uint32_t id,
                               const void* target) {
    uint8_t* p = out;
    const auto bytes = [&](std::initializer_list<uint8_t> list) {
        for (uint8_t b : list) *p++ = b;
    };
    const auto address = [&](const volatile void* value) {
        const uint64_t v = reinterpret_cast<uint64_t>(value);
        std::memcpy(p, &v, 8);
        p += 8;
    };
    uint8_t* skip = nullptr;
    if (flag) {
        bytes({0x48, 0xB8}), address(flag);       // mov rax, flag
        bytes({0x83, 0x38, 0x00});                // cmp dword ptr [rax], 0
        bytes({0x74, 0x00});                      // je go
        skip = p - 1;
    }
    bytes({0x51, 0x52, 0x41, 0x50, 0x41, 0x51});  // push rcx, rdx, r8, r9
    bytes({0x48, 0x83, 0xEC, 0x68});              // sub rsp, 0x68 (keeps it 16-aligned)
    bytes({0x0F, 0x11, 0x44, 0x24, 0x20});        // movups [rsp+0x20], xmm0
    bytes({0x0F, 0x11, 0x4C, 0x24, 0x30});        // movups [rsp+0x30], xmm1
    bytes({0x0F, 0x11, 0x54, 0x24, 0x40});        // movups [rsp+0x40], xmm2
    bytes({0x0F, 0x11, 0x5C, 0x24, 0x50});        // movups [rsp+0x50], xmm3
    bytes({0xB9});                                // mov ecx, id
    std::memcpy(p, &id, 4);
    p += 4;
    bytes({0x48, 0xB8}), address(notice);         // mov rax, notice
    bytes({0xFF, 0xD0});                          // call rax
    bytes({0x0F, 0x10, 0x44, 0x24, 0x20});        // movups xmm0, [rsp+0x20]
    bytes({0x0F, 0x10, 0x4C, 0x24, 0x30});        // movups xmm1, [rsp+0x30]
    bytes({0x0F, 0x10, 0x54, 0x24, 0x40});        // movups xmm2, [rsp+0x40]
    bytes({0x0F, 0x10, 0x5C, 0x24, 0x50});        // movups xmm3, [rsp+0x50]
    bytes({0x48, 0x83, 0xC4, 0x68});              // add rsp, 0x68
    bytes({0x41, 0x59, 0x41, 0x58, 0x5A, 0x59});  // pop r9, r8, rdx, rcx
    if (skip) *skip = static_cast<uint8_t>(p - skip - 1);
    bytes({0x48, 0xB8}), address(target);         // go: mov rax, target
    bytes({0xFF, 0xE0});                          // jmp rax
    return static_cast<size_t>(p - out);
}

}  // namespace hvr
