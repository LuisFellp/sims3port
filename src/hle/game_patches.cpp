// SPDX-License-Identifier: GPL-2.0-or-later
// Small code patches to the game image, each one checked word by word against the original bytes
// (another build of the .s3e is left untouched). S3E_GAME_PATCHES=0 disables them all.
//
// screen-fade-dt (NOTES.md "Meta 144 FPS"): the main loop (0x4a1217ec) passes the frame time in ms,
// clamped to 135, to 0x4a010150, whose screen fade does
//     4a0101cc  asr r0, r5, #3        ; dt / 8
//     4a0101d0  mul r1, r1, r3        ; rate
//     4a0101d4  cmp r3, #0
//     4a0101d8  mla r3, r0, r1, r2    ; fade += (dt / 8) * rate
// Below 8 ms per frame (> 125 FPS) dt/8 is 0: the fade never advances and the UI ignores input while
// it is "in transition" (measured: 135 FPS ok, 140 FPS slow, 144 FPS stuck forever).
// The fade value is an RGB colour (0x00RRGGBB, full = white) and rate is a multiple of 0x010101, so the
// fade must only ever move by whole multiples of rate: any fraction (dt*rate/8, rate/8) carries
// between the bytes and tints the screen red/green/blue (first two versions of this patch; user
// report 2026-12-04, 7 tinted frames out of 159 during New Game -> Create-a-Sim, 0 without patch).
// Fix: the 8 ms steps are counted on the host with the leftover milliseconds carried to the next frame
// (per fade object, r4), exactly the original arithmetic at 60 FPS and the same speed at any rate:
//     4a0101c0  bl   fade_steps          ; r0 = (carry + dt) / 8, carry = (carry + dt) % 8
//               ldr  r3, [r4, #0x448] ; ldr r1, [r4, #0x44c] ; ldr r2, [r4, #0x444]
//               mul  r1, r1, r3 ; cmp r3, #0 ; mla r3, r0, r1, r2   (original order and flags)
// lr is saved by the function's own push {r4, r5, r6, lr}, so the bl is free to clobber it.
#include <cstdlib>
#include <unordered_map>
#include <vector>

#include "emu.h"
#include "log.h"

namespace s3e {

namespace {
struct Patch {
    const char* name;
    uint32_t addr;
    std::vector<uint32_t> orig, repl;  // repl word kBlHost = "bl <host thunk>"
    Emu::FastSvc fast = nullptr;
    HleFn slow = nullptr;
};
constexpr uint32_t kBlHost = 0xffffffffu;

std::unordered_map<uint32_t, uint32_t> g_fade_carry;  // fade object -> leftover ms (< 8)
uint32_t FadeSteps(uint32_t obj, uint32_t dt) {
    uint32_t& carry = g_fade_carry[obj];
    const uint32_t t = carry + dt;
    carry = t & 7;
    return t >> 3;
}
void FadeStepsFast(uint32_t* r) { r[0] = FadeSteps(r[4], r[5]); }
uint64_t FadeStepsSlow(Call& c) { return FadeSteps(c.emu.Reg(4), c.emu.Reg(5)); }

const Patch kPatches[] = {
    {"screen-fade-dt", 0x4a0101c0,
     {0xe5943448, 0xe594144c, 0xe5942444, 0xe1a001c5, 0xe0010391, 0xe3530000, 0xe0232190},
     {kBlHost, 0xe5943448, 0xe594144c, 0xe5942444, 0xe0010391, 0xe3530000, 0xe0232190},
     FadeStepsFast, FadeStepsSlow},
};
}  // namespace

void ApplyGamePatches(Emu& emu) {
    if (const char* e = std::getenv("S3E_GAME_PATCHES"); e && *e == '0') {
        LOGW("patch", "game patches disabled (S3E_GAME_PATCHES=0)");
        return;
    }
    for (const Patch& p : kPatches) {
        bool match = true;
        for (size_t i = 0; i < p.orig.size(); ++i) match &= emu.R32(p.addr + 4 * static_cast<uint32_t>(i)) == p.orig[i];
        if (!match) {
            LOGW("patch", "%s: code at 0x%08x differs from the known build, not patched", p.name, p.addr);
            continue;
        }
        uint32_t thunk = 0;
        if (p.slow) {
            thunk = emu.AddHostFunction(p.name, "", p.slow);
            if (!thunk) {
                LOGW("patch", "%s: no room for a host function, not patched", p.name);
                continue;
            }
            if (p.fast && !std::getenv("S3E_DIFF")) emu.SetFastSvc((thunk - gmap::kThunkBase) / 8, p.fast);
        }
        for (size_t i = 0; i < p.repl.size(); ++i) {
            const uint32_t at = p.addr + 4 * static_cast<uint32_t>(i);
            uint32_t w = p.repl[i];
            if (w == kBlHost) w = 0xEB000000u | ((static_cast<int32_t>(thunk - (at + 8)) >> 2) & 0x00FFFFFFu);
            emu.W32(at, w);
        }
        LOGI("patch", "%s applied at 0x%08x", p.name, p.addr);
    }
}

}  // namespace s3e
