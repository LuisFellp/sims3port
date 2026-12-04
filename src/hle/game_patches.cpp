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
// hud-counter-step (NOTES.md "Meta 144 FPS"): 0x4a08dfe4(cur, target, dt, shift) moves an animated HUD
// number (money: HUD update 0x4a091578, shift 9; a second one at 0x4a099128, shift 8) towards its
// target by step = (target-cur)*dt >> shift (exponential, time-based), but never by less than 1 per call:
// a zero step becomes sign(diff) (bl 0x4a05c300), and asr rounds negative steps down to -1. For small
// differences (a §10 purchase) the counter therefore moved 1 per frame: 167 ms at 60 FPS, ~55 ms at 180.
// Replaced by a host version (b thunk at the entry): the same step, with the minimum of 1 per call turned
// into 1 per 1/60 s (leftover time carried per call site, keyed by lr). Same average result at 60 FPS.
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
constexpr uint32_t kBlHost = 0xffffffffu;  // bl <thunk>: returns after the patched instruction
constexpr uint32_t kBHost = 0xfffffffeu;   // b <thunk>: replaces the whole function (thunk does bx lr)

std::unordered_map<uint32_t, uint32_t> g_fade_carry;  // fade object -> leftover ms (< 8)
uint32_t FadeSteps(uint32_t obj, uint32_t dt) {
    uint32_t& carry = g_fade_carry[obj];
    const uint32_t t = carry + dt;
    carry = t & 7;
    return t >> 3;
}
void FadeStepsFast(uint32_t* r) { r[0] = FadeSteps(r[4], r[5]); }
uint64_t FadeStepsSlow(Call& c) { return FadeSteps(c.emu.Reg(4), c.emu.Reg(5)); }

std::unordered_map<uint32_t, uint32_t> g_step_carry;  // call site -> leftover time (units of 1/3 ms)
uint32_t HudCounterStep(uint32_t cur_u, uint32_t tgt_u, uint32_t dt_u, uint32_t sh, uint32_t site) {
    const int32_t cur = static_cast<int32_t>(cur_u), tgt = static_cast<int32_t>(tgt_u);
    uint32_t& carry = g_step_carry[site];
    if (cur == tgt) {
        carry = 0;
        return cur_u;
    }
    const int32_t diff = static_cast<int32_t>(tgt_u - cur_u);
    const int32_t prod = static_cast<int32_t>(dt_u * static_cast<uint32_t>(diff));  // mul, as the original
    int32_t step = prod >> (sh & 31);
    carry += 3 * dt_u;                                // 1/60 s = 50 units of 1/3 ms
    const int32_t min_steps = static_cast<int32_t>(carry / 50);
    carry %= 50;
    const int32_t one = 1 << (sh & 31);
    if (diff > 0 && step == 0) step = min_steps;                          // was: + sign(diff) = +1
    else if (diff < 0 && step == -1 && prod > -one) step = -min_steps;    // was: asr rounding to -1
    int32_t next = cur + step;
    if (diff > 0 && next > tgt) next = tgt;
    if (diff < 0 && next < tgt) next = tgt;
    static const bool log = std::getenv("S3E_LOG_HUDSTEP") != nullptr;  // tests: one line per step
    if (log) LOGI("patch", "hud-counter-step site 0x%08x dt %u: %d -> %d (target %d)", site, dt_u, cur, next, tgt);
    return static_cast<uint32_t>(next);
}
void HudCounterStepFast(uint32_t* r) { r[0] = HudCounterStep(r[0], r[1], r[2], r[3], r[14]); }
uint64_t HudCounterStepSlow(Call& c) {
    return HudCounterStep(c.emu.Reg(0), c.emu.Reg(1), c.emu.Reg(2), c.emu.Reg(3), c.emu.Reg(14));
}

const Patch kPatches[] = {
    {"screen-fade-dt", 0x4a0101c0,
     {0xe5943448, 0xe594144c, 0xe5942444, 0xe1a001c5, 0xe0010391, 0xe3530000, 0xe0232190},
     {kBlHost, 0xe5943448, 0xe594144c, 0xe5942444, 0xe0010391, 0xe3530000, 0xe0232190},
     FadeStepsFast, FadeStepsSlow},
    {"hud-counter-step", 0x4a08dfe4, {0xe1500001, 0xe92d4010, 0xe1a04000}, {kBHost},
     HudCounterStepFast, HudCounterStepSlow},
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
            if (w == kBlHost || w == kBHost)
                w = (w == kBlHost ? 0xEB000000u : 0xEA000000u) |
                    ((static_cast<int32_t>(thunk - (at + 8)) >> 2) & 0x00FFFFFFu);
            emu.W32(at, w);
        }
        LOGI("patch", "%s applied at 0x%08x", p.name, p.addr);
    }
}

}  // namespace s3e
