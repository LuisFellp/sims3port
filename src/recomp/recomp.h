// SPDX-License-Identifier: GPL-2.0-or-later
// Runtime for statically recompiled guest functions (tools/recomp/arm2cpp.py -> src/generated/recomp_*.cpp).
//
// A recompiled function implements one guest function from its entry until it returns. Guest state
// lives in Cpu; inside a function registers and flags are C++ locals (loaded at entry, stored back
// around calls and at return). Guest memory is the host mapping shared with Unicorn (g_mem + addr).
// Calls to code that is not recompiled run in Unicorn (RecompCallGuest) and come back.
#pragma once

#include <cstdint>
#include <cstring>

namespace s3e {

class Emu;

struct Cpu {
    uint32_t r[16];
    uint32_t n, z, c, v;  // 0/1
};

using NativeFn = void (*)(Cpu&);

struct RecompEntry {
    uint32_t addr;        // guest entry (ARM)
    uint32_t first_word;  // guest instruction at the entry when translated (guards against a different image)
    NativeFn fn;
    const char* name;
};

namespace rc {
extern uint8_t* g_mem;
extern uint64_t g_native_insns;  // guest instructions executed natively (block granularity)

inline uint32_t R32(uint32_t a) { uint32_t v; std::memcpy(&v, g_mem + a, 4); return v; }
inline uint32_t R16(uint32_t a) { uint16_t v; std::memcpy(&v, g_mem + a, 2); return v; }
inline uint32_t R8(uint32_t a) { return g_mem[a]; }
inline int32_t RS16(uint32_t a) { int16_t v; std::memcpy(&v, g_mem + a, 2); return v; }
inline int32_t RS8(uint32_t a) { return static_cast<int8_t>(g_mem[a]); }
inline void W32(uint32_t a, uint32_t v) { std::memcpy(g_mem + a, &v, 4); }
inline void W16(uint32_t a, uint32_t v) { uint16_t h = static_cast<uint16_t>(v); std::memcpy(g_mem + a, &h, 2); }
inline void W8(uint32_t a, uint32_t v) { g_mem[a] = static_cast<uint8_t>(v); }

// Barrel shifter, immediate amounts (ARM encoding semantics: LSR/ASR #0 mean 32, ROR #0 is RRX).
inline uint32_t Lsr(uint32_t v, int s, uint32_t cin, uint32_t* co) {  // s in 0..32 (imm form passes 32 for #0)
    if (s == 0) { *co = cin; return v; }
    if (s < 32) { *co = (v >> (s - 1)) & 1; return v >> s; }
    if (s == 32) { *co = v >> 31; return 0; }
    *co = 0;
    return 0;
}
inline uint32_t Asr(uint32_t v, int s, uint32_t cin, uint32_t* co) {
    if (s == 0) { *co = cin; return v; }
    if (s < 32) { *co = (static_cast<int32_t>(v) >> (s - 1)) & 1; return static_cast<uint32_t>(static_cast<int32_t>(v) >> s); }
    *co = v >> 31;
    return (v >> 31) ? 0xFFFFFFFFu : 0;
}
inline uint32_t Lsl(uint32_t v, int s, uint32_t cin, uint32_t* co) {
    if (s == 0) { *co = cin; return v; }
    if (s < 32) { *co = (v >> (32 - s)) & 1; return v << s; }
    if (s == 32) { *co = v & 1; return 0; }
    *co = 0;
    return 0;
}
inline uint32_t Ror(uint32_t v, int s, uint32_t cin, uint32_t* co) {
    if (s == 0) { *co = cin; return v; }
    s &= 31;
    if (s == 0) { *co = v >> 31; return v; }
    uint32_t r = (v >> s) | (v << (32 - s));
    *co = r >> 31;
    return r;
}
inline uint32_t Rrx(uint32_t v, uint32_t cin, uint32_t* co) {
    *co = v & 1;
    return (v >> 1) | (cin << 31);
}
inline uint32_t Clz(uint32_t v) {
    if (!v) return 32;
    uint32_t n = 0;
    while (!(v & 0x80000000u)) { v <<= 1; ++n; }
    return n;
}

// libgcc soft-float replaced by host IEEE single precision (same rounding: round-to-nearest-even).
inline float F(uint32_t w) { float f; std::memcpy(&f, &w, 4); return f; }
inline uint32_t W(float f) { uint32_t w; std::memcpy(&w, &f, 4); return w; }

}  // namespace rc

// Runtime services used by generated code.
void RecompCallGuest(Cpu& s, uint32_t target);      // run target in Unicorn until it returns; s.r[15] = return pc
void RecompCall(Cpu& s, uint32_t target);           // native if recompiled, else RecompCallGuest
void RecompBadReturn(uint32_t fn, uint32_t site, uint32_t expected, uint32_t got);

// Install: patch recompiled entries in guest code to enter native code (unless --interp).
void RecompInstall(Emu& emu, bool interp);
uint64_t RecompNativeInsns();
size_t RecompFunctionCount();

}  // namespace s3e
