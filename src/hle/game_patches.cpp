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
// it is "in transition" (measured: 135 FPS ok, 140 FPS slow, 144 FPS stuck forever). Patched to
//     mul r1, r1, r3 ; mul r0, r5, r1 ; cmp r3, #0 ; add r3, r2, r0, asr #3   ; fade += dt*rate / 8
// Same flags for the following `ble` (cmp r3 still tests the rate sign), same result at 60 FPS
// (16 ms -> 2*rate), and no truncation at any frame rate.
#include <cstdlib>
#include <vector>

#include "emu.h"
#include "log.h"

namespace s3e {

namespace {
struct Patch {
    const char* name;
    uint32_t addr;
    std::vector<uint32_t> orig, repl;
};
const Patch kPatches[] = {
    {"screen-fade-dt", 0x4a0101cc, {0xe1a001c5, 0xe0010391, 0xe3530000, 0xe0232190},
     {0xe0010391, 0xe0000195, 0xe3530000, 0xe08231c0}},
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
        for (size_t i = 0; i < p.repl.size(); ++i) emu.W32(p.addr + 4 * static_cast<uint32_t>(i), p.repl[i]);
        LOGI("patch", "%s applied at 0x%08x", p.name, p.addr);
    }
}

}  // namespace s3e
