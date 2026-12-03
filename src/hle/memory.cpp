// SPDX-License-Identifier: GPL-2.0-or-later
// s3eMemory. Behaviour cross-checked with OlhaGatito/The-Sims-3-Android-port s3e_runtime.c (MIT):
// once the game installs its own manager (s3eMemorySetUserMemMgr) the base allocators forward to it.
#include "emu.h"
#include "log.h"

namespace s3e {
namespace {
struct UserMgr {
    uint32_t alloc = 0, realloc = 0, free = 0;
} g_mgr;
bool g_in_mgr = false;
uint32_t g_heap_index = 0;
constexpr uint32_t kReportedHeap = 128u << 20;  // what we tell the game a heap holds

enum : uint32_t { S3E_MEMORY_SIZE = 0, S3E_MEMORY_FREE = 1, S3E_MEMORY_USED = 2, S3E_MEMORY_LFB = 3, S3E_MEMORY_HEAP = 4 };
}  // namespace

// Memory the game may later s3eFree/s3eRealloc: goes through its own manager when installed.
uint32_t GuestMalloc(Emu& emu, uint32_t size) {
    if (g_mgr.alloc && !g_in_mgr) {
        g_in_mgr = true;
        uint32_t p = emu.CallGuest(g_mgr.alloc, {size});
        g_in_mgr = false;
        return p;
    }
    return emu.Alloc(size);
}

HLE(s3eMallocBase) {
    if (g_mgr.alloc && !g_in_mgr) {
        g_in_mgr = true;
        uint32_t p = c.emu.CallGuest(g_mgr.alloc, {c.u(0)});
        g_in_mgr = false;
        if (!p) LOGW("mem", "game allocator refused %u bytes", c.u(0));
        return p;
    }
    return c.emu.Alloc(c.u(0));
}

HLE(s3eReallocBase) {
    if (g_mgr.realloc && !g_in_mgr) {
        g_in_mgr = true;
        uint32_t p = c.emu.CallGuest(g_mgr.realloc, {c.u(0), c.u(1)});
        g_in_mgr = false;
        return p;
    }
    return c.emu.Realloc(c.u(0), c.u(1));
}

HLE(s3eFreeBase) {
    if (g_mgr.free && !g_in_mgr) {
        g_in_mgr = true;
        c.emu.CallGuest(g_mgr.free, {c.u(0)});
        g_in_mgr = false;
        return 0;
    }
    c.emu.Free(c.u(0));
    return 0;
}

HLE(s3eMemorySetUserMemMgr) {
    uint32_t p = c.u(0);
    if (!p) {
        g_mgr = {};
        return 0;
    }
    g_mgr.alloc = c.emu.R32(p);
    g_mgr.realloc = c.emu.R32(p + 4);
    g_mgr.free = c.emu.R32(p + 8);
    LOGI("mem", "user memory manager: alloc=0x%08x realloc=0x%08x free=0x%08x", g_mgr.alloc, g_mgr.realloc, g_mgr.free);
    return 0;
}

HLE(s3eMemoryGetInt) {
    uint32_t used = c.emu.HeapUsed();
    switch (c.u(0)) {
        case S3E_MEMORY_SIZE: return kReportedHeap;
        case S3E_MEMORY_FREE: return kReportedHeap - (used < kReportedHeap ? used : 0);
        case S3E_MEMORY_USED: return used;
        case S3E_MEMORY_LFB: return kReportedHeap - (used < kReportedHeap ? used : 0);
        case S3E_MEMORY_HEAP: return g_heap_index;
        default:
            LOGW("mem", "s3eMemoryGetInt(%u)", c.u(0));
            return 0;
    }
}

HLE(s3eMemorySetInt) {
    if (c.u(0) == S3E_MEMORY_HEAP) g_heap_index = c.u(1);
    LOGD("mem", "s3eMemorySetInt(%u, %d)", c.u(0), c.i(1));
    return 0;
}

HLE(s3eMemoryHeapCreate) {
    LOGD("mem", "s3eMemoryHeapCreate(%u)", c.u(0));
    return 0;  // all heaps share the guest arena
}

}  // namespace s3e
