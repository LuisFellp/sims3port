// SPDX-License-Identifier: GPL-2.0-or-later
// libgcc soft-float (ieee754-sf.S) entry points in the game image, replaced by host float math.
// The game is built for ARMv5TE without an FPU: every float add/sub/mul/div is a call into these
// routines, ~70% of guest time while loading a game (S3E_PROFILE, NOTES.md).
//
// Each entry is patched with `b <thunk>` (one ARM instruction, so the fsub -> fadd fall-through
// 4 bytes apart stays intact). Each call then costs one Unicorn exit, still far cheaper than the
// 30-60 emulated instructions: New Game -> Create-a-Sim went from >114 s to <14 s (NOTES.md).
// With Unicorn the per-call exit costs more than the emulated routine in Create-a-Sim (40 -> 16 FPS),
// so it is opt-in there (S3E_SOFTFLOAT_HLE=1). With dynarmic it is the default: the CallSVC callback
// runs the raw function on the registers (Emu::SetFastSvc), no exit bookkeeping (NOTES.md "Meta 144").
// Host float math gives the same IEEE results (round-to-nearest-even, denormals kept).
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "emu.h"
#include "ref_engine.h"
#include "log.h"

namespace s3e {

namespace {
float F(uint32_t w) {
    float f;
    std::memcpy(&f, &w, 4);
    return f;
}
uint32_t W(float f) {
    uint32_t w;
    std::memcpy(&w, &f, 4);
    return w;
}
// Raw versions on the two 32-bit argument words (r0, r1) -> r0.
uint32_t Fadd(uint32_t a, uint32_t b) { return W(F(a) + F(b)); }
uint32_t Fsub(uint32_t a, uint32_t b) { return W(F(a) - F(b)); }
uint32_t Frsub(uint32_t a, uint32_t b) { return W(F(b) - F(a)); }
uint32_t Fmul(uint32_t a, uint32_t b) { return W(F(a) * F(b)); }
uint32_t Fdiv(uint32_t a, uint32_t b) { return W(F(a) / F(b)); }
uint32_t Fcmpeq(uint32_t a, uint32_t b) { return F(a) == F(b); }
uint32_t Fcmplt(uint32_t a, uint32_t b) { return F(a) < F(b); }
uint32_t Fcmple(uint32_t a, uint32_t b) { return F(a) <= F(b); }
uint32_t Fcmpge(uint32_t a, uint32_t b) { return F(a) >= F(b); }
uint32_t Fcmpgt(uint32_t a, uint32_t b) { return F(a) > F(b); }
uint32_t Cmp(float a, float b, int32_t unord) {
    if (a != a || b != b) return static_cast<uint32_t>(unord);
    return static_cast<uint32_t>(a < b ? -1 : a > b ? 1 : 0);
}
uint32_t Cmpsf2(uint32_t a, uint32_t b) { return Cmp(F(a), F(b), 1); }
uint32_t Gtsf2(uint32_t a, uint32_t b) { return Cmp(F(a), F(b), -1); }
uint32_t F2iz(uint32_t a, uint32_t) {
    float f = F(a);
    if (f != f) return 0;
    if (f >= 2147483648.0f) return 0x7FFFFFFFu;
    if (f <= -2147483648.0f) return 0x80000000u;
    return static_cast<uint32_t>(static_cast<int32_t>(f));
}
uint32_t I2f(uint32_t a, uint32_t) { return W(static_cast<float>(static_cast<int32_t>(a))); }
uint32_t Ui2f(uint32_t a, uint32_t) { return W(static_cast<float>(a)); }

using RawFn = uint32_t (*)(uint32_t, uint32_t);
template <RawFn Fn>
uint64_t Slow(Call& c) { return Fn(c.u(0), c.u(1)); }  // normal HLE dispatch (Unicorn, diff mode)
template <RawFn Fn>
void Fast(uint32_t* r) { r[0] = Fn(r[0], r[1]); }   // dynarmic fast SVC path

struct Entry {
    const char* name;
    uint32_t addr;
    uint32_t first_word;  // expected instruction at the entry (guards against another build)
    HleFn fn;
    Emu::FastSvc fast;
};
#define SF(name, addr, word, fn) {name, addr, word, Slow<fn>, Fast<fn>}

const Entry kEntries[] = {
    SF("__aeabi_frsub", 0x4a1b2114, 0xe2200102, Frsub),  // eor r0, r0, #0x80000000
    SF("__aeabi_fsub", 0x4a1b211c, 0xe2211102, Fsub),    // eor r1, r1, #0x80000000
    SF("__aeabi_fadd", 0x4a1b2120, 0xe1b02080, Fadd),    // lsls r2, r0, #1
    SF("__aeabi_fmul", 0x4a1b2364, 0xe3a0c0ff, Fmul),    // mov ip, #0xff
    SF("__aeabi_fdiv", 0x4a1b24fc, 0xe3a0c0ff, Fdiv),    // mov ip, #0xff
    SF("__gtsf2", 0x4a1b265c, 0xe3e0c000, Gtsf2),        // mvn ip, #0   (also __gesf2)
    SF("__ltsf2", 0x4a1b2664, 0xe3a0c001, Cmpsf2),       // mov ip, #1   (also __lesf2)
    SF("__cmpsf2", 0x4a1b266c, 0xe3a0c001, Cmpsf2),      // mov ip, #1   (also __eqsf2/__nesf2)
    SF("__aeabi_fcmpeq", 0x4a1b26f4, 0xe52de008, Fcmpeq),  // str lr, [sp, #-8]!
    SF("__aeabi_fcmplt", 0x4a1b2708, 0xe52de008, Fcmplt),
    SF("__aeabi_fcmple", 0x4a1b271c, 0xe52de008, Fcmple),
    SF("__aeabi_fcmpge", 0x4a1b2730, 0xe52de008, Fcmpge),
    SF("__aeabi_fcmpgt", 0x4a1b2744, 0xe52de008, Fcmpgt),
    SF("__aeabi_f2iz", 0x4a1b2758, 0xe1a02080, F2iz),    // lsl r2, r0, #1
    SF("__aeabi_ui2f", 0x4a1b22b0, 0xe3a03000, Ui2f),    // mov r3, #0
    SF("__aeabi_i2f", 0x4a1b22b8, 0xe2103102, I2f),      // ands r3, r0, #0x80000000
};
}  // namespace

// ---- differential mode (S3E_SOFTFLOAT_DIFF=1): every call runs the host version AND the original
// guest routine (through a trampoline holding the overwritten first instruction), logs mismatches,
// and returns the guest result so the game behaves exactly as without the patch. The guest routine
// runs in a separate reference engine (ref_engine.h), not nested in the main one.
namespace {
std::vector<int> g_entry_of_import;   // import index -> kEntries index
uint32_t g_tramp[sizeof(kEntries) / sizeof(kEntries[0])];
uint64_t g_diff_calls = 0, g_diff_bad = 0;
RefEngine g_ref;

uint64_t Diff(Call& c) {
    int k = c.index < g_entry_of_import.size() ? g_entry_of_import[c.index] : -1;
    if (k < 0) return 0;
    const Entry& en = kEntries[k];
    uint32_t host = static_cast<uint32_t>(en.fn(c));
    static bool in_ref = false;
    if (in_ref) return host;  // libgcc-internal call made by the reference run itself (e.g. fcmp -> cmpsf2)
    in_ref = true;
    uint32_t ref = g_ref.Call(g_tramp[k], c.u(0), c.u(1));
    in_ref = false;
    ++g_diff_calls;
    if (host != ref) {
        ++g_diff_bad;
        if (g_diff_bad <= 60 || (g_diff_bad & (g_diff_bad - 1)) == 0)
            LOGW("sfdiff", "%s(0x%08x, 0x%08x) host=0x%08x guest=0x%08x  [%g, %g]  (%llu bad / %llu)", en.name,
                 c.u(0), c.u(1), host, ref, F(c.u(0)), F(c.u(1)), static_cast<unsigned long long>(g_diff_bad),
                 static_cast<unsigned long long>(g_diff_calls));
    }
    return ref;
}

uint32_t B(uint32_t from, uint32_t to) {
    return 0xEA000000u | (static_cast<uint32_t>(static_cast<int32_t>(to - (from + 8)) >> 2) & 0x00FFFFFFu);
}
}  // namespace

void SoftFloatPatch(Emu& emu, bool interp) {
    const char* e = std::getenv("S3E_SOFTFLOAT_HLE");
    const char* d0 = std::getenv("S3E_SOFTFLOAT_DIFF");
    // Default: on with dynarmic (fast SVC path, ~5x cheaper than the guest routine), off with Unicorn
    // (each call is a full Unicorn exit). S3E_SOFTFLOAT_HLE=0/1 overrides.
    const bool want = e ? *e != '0' : (emu.UsingDynarmic() || (d0 && *d0 != '0'));
    if (interp || !want) {
        LOGI("softfloat", "soft-float runs in the guest (%s)", interp ? "--interp" : "S3E_SOFTFLOAT_HLE=1 to replace");
        return;
    }
    const char* d = std::getenv("S3E_SOFTFLOAT_DIFF");
    const bool diff = d && *d != '0';
    const size_t n = sizeof(kEntries) / sizeof(kEntries[0]);
    if (diff) {
        // Trampolines: [original first instruction][b entry+4]. fsub/frsub continue into fadd, which
        // is patched too, so they branch to fadd's trampoline instead.
        size_t fadd = 2;
        for (size_t k = 0; k < n; ++k) {
            const Entry& en = kEntries[k];
            g_tramp[k] = emu.AddHostFunction(std::string(en.name) + "#orig", "", nullptr);
            emu.W32(g_tramp[k], en.first_word);
        }
        for (size_t k = 0; k < n; ++k) {
            uint32_t cont = (k < fadd) ? g_tramp[fadd] : kEntries[k].addr + 4;
            emu.W32(g_tramp[k] + 4, B(g_tramp[k] + 4, cont));
        }
        if (!g_ref.Init(emu)) {
            LOGE("softfloat", "reference engine failed; differential mode off");
            return;
        }
        LOGW("softfloat", "differential mode: host and guest soft-float both run on every call");
    }
    for (size_t k = 0; k < n; ++k) {
        const Entry& en = kEntries[k];
        if (emu.R32(en.addr) != en.first_word) {
            LOGW("softfloat", "%s at 0x%08x: unexpected code 0x%08x, not patched", en.name, en.addr,
                 emu.R32(en.addr));
            continue;
        }
        uint32_t thunk = emu.AddHostFunction(en.name, "ii", diff ? Diff : en.fn);
        uint32_t idx = (thunk - gmap::kThunkBase) / 8;
        if (g_entry_of_import.size() <= idx) g_entry_of_import.resize(idx + 1, -1);
        g_entry_of_import[idx] = static_cast<int>(k);
        if (!diff) emu.SetFastSvc(idx, en.fast);
        int32_t off = static_cast<int32_t>(thunk - (en.addr + 8)) >> 2;
        emu.W32(en.addr, 0xEA000000u | (static_cast<uint32_t>(off) & 0x00FFFFFFu));  // b thunk
        LOGD("softfloat", "%s at 0x%08x -> host (thunk 0x%08x)", en.name, en.addr, thunk);
    }
}

}  // namespace s3e
