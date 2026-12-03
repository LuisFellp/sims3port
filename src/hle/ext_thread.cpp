// SPDX-License-Identifier: GPL-2.0-or-later
// s3eThread extension (s3eExtGetHash 0xcc0b4a28, 80-byte table = 20 function pointers).
//
// Evidence:
//  - the game asks for it at startup (logged: hash 0xcc0b4a28, size 80) and, when refused, its
//    pthread_mutex_lock (0x4a18981c) fails and libstdc++ aborts with __concurrence_lock_error;
//  - the game keeps the table at [flags+4 .. flags+0x54) with an "unavailable" byte at +0x54
//    (wrapper 0x4a188f68); wrapper 0x4a188e88 calls slot 3 through `ldr ip,[ip,#0x10]`;
//  - slot semantics as measured on device by OlhaGatito/The-Sims-3-Android-port (MIT,
//    loader/src/s3e_runtime.c): 4 = GetCurrent (must return a thread index in [4000,4128], the
//    module uses 4000 for the main thread), 9 = LockCreate, 11 = LockDestroy,
//    12 = LockAcquire(lock, timeout), 13 = LockRelease, 14 = CondCreate; 0-2 (create/join/detach)
//    are never called. Every slot is logged on first use so the mapping is re-verified here.
//  - slot 3 = thread create (entry, userdata, ...): measured here. Its only caller is "Name Your Sim"
//    in Create-a-Sim (0x4a0be684 -> wrapper 0x4a188e88 -> slot 3 with entry 0x4a0b2e10, which calls
//    s3eOSReadStringUTF8), then slot 6 on the returned handle. The game is single-threaded here, so
//    the entry runs to completion synchronously (the dialog blocks anyway) and a dummy handle is returned.
//
// The guest is single-threaded (Marmalade is cooperative), so locks are recursion counters.
#include <map>
#include <string>

#include "emu.h"
#include "log.h"

namespace s3e {

namespace {
constexpr uint32_t kThreadHash = 0xcc0b4a28;
constexpr uint32_t kMainThreadId = 4000;
uint32_t g_next_handle = 0x7000;  // small opaque non-null handles
std::map<uint32_t, int> g_locks;  // handle -> recursion depth
uint64_t g_slot_calls[20];

void Note(int slot, const Call& c) {
    if (g_slot_calls[slot]++ < 2)
        LOGD("thread", "slot %d(0x%08x, 0x%08x, 0x%08x) lr=0x%08x", slot, c.u(0), c.u(1), c.u(2), c.emu.Reg(14));
}

template <int N>
uint64_t SlotOk(Call& c) {
    if (g_slot_calls[N] == 0) LOGI("thread", "slot %d first call (0x%08x, 0x%08x) -> 0", N, c.u(0), c.u(1));
    Note(N, c);
    return 0;
}

uint64_t SlotUnsupported(Call& c) {
    LOGW("thread", "game asked for thread create/join/detach (slot via lr=0x%08x, a=0x%08x): refused",
         c.emu.Reg(14), c.u(0));
    return static_cast<uint32_t>(-1);
}

uint64_t CreateSync(Call& c) {
    Note(3, c);
    const uint32_t entry = c.u(0), arg = c.u(1);
    LOGI("thread", "thread create entry=0x%08x arg=0x%08x: run synchronously", entry, arg);
    uint32_t r = c.emu.CallGuest(entry, {arg});
    LOGI("thread", "thread entry 0x%08x returned 0x%x", entry, r);
    return g_next_handle++;
}

uint64_t GetCurrent(Call& c) {
    Note(4, c);
    return kMainThreadId;
}
uint64_t LockCreate(Call& c) {
    Note(9, c);
    uint32_t h = g_next_handle++;
    g_locks[h] = 0;
    return h;
}
uint64_t LockDestroy(Call& c) {
    Note(11, c);
    return g_locks.erase(c.u(0)) ? 0 : static_cast<uint32_t>(-1);
}
uint64_t LockAcquire(Call& c) {
    Note(12, c);
    auto it = g_locks.find(c.u(0));
    if (it == g_locks.end()) return static_cast<uint32_t>(-1);
    it->second++;
    return 0;
}
uint64_t LockRelease(Call& c) {
    Note(13, c);
    auto it = g_locks.find(c.u(0));
    if (it == g_locks.end() || it->second == 0) return static_cast<uint32_t>(-1);
    it->second--;
    return 0;
}
uint64_t CondCreate(Call& c) {
    Note(14, c);
    return g_next_handle++;
}

struct Slot {
    const char* name;
    HleFn fn;
};
const Slot kSlots[20] = {
    {"s3eThread.slot0", SlotUnsupported}, {"s3eThread.slot1", SlotUnsupported},
    {"s3eThread.slot2", SlotUnsupported}, {"s3eThread.Create", CreateSync},
    {"s3eThread.GetCurrent", GetCurrent},  {"s3eThread.slot5", SlotOk<5>},
    {"s3eThread.slot6", SlotOk<6>},        {"s3eThread.slot7", SlotOk<7>},
    {"s3eThread.slot8", SlotOk<8>},        {"s3eThread.LockCreate", LockCreate},
    {"s3eThread.slot10", SlotOk<10>},      {"s3eThread.LockDestroy", LockDestroy},
    {"s3eThread.LockAcquire", LockAcquire}, {"s3eThread.LockRelease", LockRelease},
    {"s3eThread.CondCreate", CondCreate},  {"s3eThread.slot15", SlotOk<15>},
    {"s3eThread.slot16", SlotOk<16>},      {"s3eThread.slot17", SlotOk<17>},
    {"s3eThread.slot18", SlotOk<18>},      {"s3eThread.slot19", SlotOk<19>},
};
}  // namespace

// Fills an extension's function table. Returns false if we do not provide that extension.
bool ExtProvideOsReadString(Emu& emu, uint32_t table, uint32_t size);  // hle/ext_osreadstring.cpp

bool ExtProvide(Emu& emu, uint32_t hash, uint32_t table, uint32_t size) {
    if (hash == 0x9fe3ea45u) return ExtProvideOsReadString(emu, table, size);  // s3eOSReadString
    if (hash != kThreadHash) return false;
    if (size != 80 || !emu.Valid(table, size)) {
        LOGW("ext", "s3eThread requested with size %u (expected 80)", size);
        return false;
    }
    for (uint32_t i = 0; i < 20; ++i) emu.W32(table + 4 * i, emu.AddHostFunction(kSlots[i].name, "iiii", kSlots[i].fn));
    LOGI("ext", "s3eThread provided (20 slots, single-threaded locks)");
    return true;
}

}  // namespace s3e
