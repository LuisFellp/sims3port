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
#include <cstdio>
#include <cstdlib>
#include <string>
#include <unordered_map>
#include <vector>

#include "emu.h"
#include "log.h"
#include "mods.h"
#include "settings_menu.h"

namespace s3e {

namespace {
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

// options-port-row / options-port-tap: the game's Options screen (main menu and in-game "..." menu) shows
// a list of ids built by 0x4a08b494 with 0x4a010db4(list, id): 0x835 Sound, 0x836 Music, 0x838
// Tutorials, 0x839 Autonomous (bl at 0x4a08b8b8). The in-game list (screen+0x110) is a copy of these
// four; the main-menu list (screen+0xfc) adds 1 Language (when available) and 0x83c Reset Data. A row
// shows string (id - 0x800) of strings_generic.bin; a tap calls 0x4a08d8e4(screen, id), which ignores
// ids it does not know. The row patch appends kPortRowId right after Autonomous, so both lists get it
// (its text is appended to strings_generic.bin by hle/file.cpp); the tap patch opens the port settings.
constexpr uint32_t kPortRowId = 0x800 + 1256;
// Rows added by hook DLLs (S3eModApi::add_option, mods.cpp) come after the port's row. The list is a
// fixed buffer allocated at the top of 0x4a08b494: 10 words (11 with the Language row), the item ids
// from word 5, so the four game rows plus the port's row fill it. options-list-room grows it by 8 words
// (mov r4, #size / mov r7, #words at 0x4a08b4bc and 0x4a08d768) for up to kModRowsMax mod rows.
constexpr int kModRowsMax = 8;
uint64_t OptionsAddRowsSlow(Call& c) {
    const uint32_t list = c.emu.Reg(0), id = c.emu.Reg(1);
    c.emu.CallGuest(0x4a010db4, {list, id});
    uint64_t r = c.emu.CallGuest(0x4a010db4, {list, kPortRowId});
    int room = kModRowsMax;
    for (uint32_t mod_id : ModsOptionIds()) {
        if (room-- <= 0) {
            LOGW("patch", "Options: more than %d mod rows, row 0x%x left out", kModRowsMax, mod_id);
            continue;
        }
        r = c.emu.CallGuest(0x4a010db4, {list, mod_id});
    }
    return r;
}
void OptionsTap(uint32_t id) {
    if (ModsOptionTap(id)) {
        LOGI("patch", "Options: mod row 0x%x tapped", id);
        return;
    }
    if (id != kPortRowId) return;
    LOGI("patch", "Options: port settings row tapped");
    SettingsRequestOpen();
}
void OptionsTapFast(uint32_t* r) {
    r[4] = r[1];  // the replaced mov r4, r1
    OptionsTap(r[1]);
}
uint64_t OptionsTapSlow(Call& c) {
    c.emu.SetReg(4, c.emu.Reg(1));
    OptionsTap(c.emu.Reg(1));
    return c.emu.Reg(0);  // the dispatcher writes r0
}


// S3E_PROBE=<hex>[,<hex>...] (research, dynarmic only): the instruction at each address is moved to a
// guest trampoline {svc #thunk; <instruction>; b back} and the svc logs r0-r5, lr and a heuristic call
// chain. Branches and pc-relative instructions cannot be moved and are refused. S3E_PROBE_MAX (default
// 20) limits the lines per address.
std::unordered_map<uint32_t, uint32_t> g_probe_at;   // trampoline + 4 -> probed address
std::unordered_map<uint32_t, uint32_t> g_probe_hits;
Emu* g_probe_emu = nullptr;
void ProbeFast(uint32_t* r) {
    const uint32_t at = g_probe_at.count(r[15]) ? g_probe_at[r[15]] : 0;
    static const uint32_t max = [] { const char* m = std::getenv("S3E_PROBE_MAX"); return m ? std::atoi(m) : 20; }();
    if (++g_probe_hits[at] > max) return;
    LOGI("probe", "0x%08x hit %u: r0=%08x r1=%08x r2=%08x r3=%08x r4=%08x r5=%08x lr=%08x sp=%08x", at,
         g_probe_hits[at], r[0], r[1], r[2], r[3], r[4], r[5], r[14], r[13]);
    g_probe_emu->LogBacktrace(r[13]);
}
uint64_t ProbeSlow(Call& c) { return c.emu.Reg(0); }

// pawn-shop (opt-in, "pawnshop = 1"): the Pawn Shop and the criminal career share one flag, world+0x4b8,
// read only through 0x4a011894 {ldrb r0, [r0, #0x4b8]; bx lr} (9 callers: the shop door 0x4a0a8790, the
// career list 0x4a0d0164, ...). The game sets it (0x4a015208, via 0x4a098354 -> 0x4a0a3c30 with the
// "all goals" popup) only when 0x4a0c4a44 finds popcount(world masks 0x4d0 | 0x4f0) equal to the goal
// count, 73 (simsdata.bin 0x253), persona goals of all six personas included. The patch makes the getter
// return 1; the saved byte is left alone, so turning the option off restores the game's own state.
constexpr const char* kPawnShopPatches = R"({"patches": [
  {"name": "pawn-shop", "addr": "0x4a011894", "orig": ["e5d004b8", "e12fff1e"], "new": ["e3a00001"]}
]})";

// S3E_FX_TEST=<group> (research, tests of bin/animdata.bin and bin/color.bin): the snack/purchase payment
// (FUN_4a059524, bl 0x4a09621c at 0x4a0595c4 = "-§N" floating text) also spawns the 2D overlay the game
// creates after social actions (FUN_4a096174(world, x, 0x460000, z, group), object type 10, drawn by
// 0x4a003fbc). Social actions are the only producer and none could be reached in the test saves; this
// lets an animdata group (and through op 10, color.bin) be seen on screen. Off unless the variable is set.
// S3E_MINIGAME_TEST=<type> (research, test of bin/minigame_repairing_board_0.bin): at the same point opens
// minigame <type> (0 cooking, 1 fishing, 2 electric repair) on the object the Sim is using, the call the
// Sim state machine makes (FUN_4a055e70 cases 0xd/0xe/0xf: FUN_4a0a9d50(world, type, object)) once its
// inventory check passes. r4 = Sim here; world = Sim+0x20, object = Sim+0xe0.
int g_fx_group = -1, g_minigame = -1;
uint64_t FxTestSlow(Call& c) {
    const uint32_t world = c.emu.Reg(0), x = c.emu.Reg(1), z = c.emu.Reg(2), amount = c.emu.Reg(3);
    const uint32_t sim = c.emu.Reg(4);
    uint64_t r = c.emu.CallGuest(0x4a09621c, {world, x, z, amount});
    if (g_fx_group >= 0) {
        LOGI("patch", "fx-test: overlay group %d", g_fx_group);
        r = c.emu.CallGuest(0x4a096174, {world, x, 0x460000u, z, static_cast<uint32_t>(g_fx_group)});
    }
    if (g_minigame >= 0) {
        const uint32_t obj = c.emu.R32(sim + 0xe0);
        LOGI("patch", "minigame-test: type %d, world 0x%08x, object 0x%08x", g_minigame, world, obj);
        c.emu.CallGuest(0x4a0a9d50, {world, static_cast<uint32_t>(g_minigame), obj, 0});
    }
    return r;
}
void ApplyFxTest(Emu& emu) {
    const char* e = std::getenv("S3E_FX_TEST");
    const char* m = std::getenv("S3E_MINIGAME_TEST");
    if ((!e || !*e) && (!m || !*m)) return;
    constexpr uint32_t kAt = 0x4a0595c4;
    if (emu.R32(kAt) != 0xeb00f314u) {
        LOGW("patch", "fx-test: code at 0x%08x differs from the known build, not patched", kAt);
        return;
    }
    if (e && *e) g_fx_group = std::atoi(e);
    if (m && *m) g_minigame = std::atoi(m);
    const uint32_t thunk = emu.AddHostFunction("fx-test", "", FxTestSlow);
    if (!thunk) return;
    emu.W32(kAt, 0xEB000000u | ((static_cast<int32_t>(thunk - (kAt + 8)) >> 2) & 0x00FFFFFFu));
    LOGI("patch", "fx-test applied at 0x%08x (group %d, minigame %d)", kAt, g_fx_group, g_minigame);
}

void ApplyProbes(Emu& emu) {
    const char* list = std::getenv("S3E_PROBE");
    if (!list || !*list) return;
    if (!emu.UsingDynarmic() || std::getenv("S3E_DIFF")) {
        LOGW("probe", "S3E_PROBE needs the dynarmic backend without S3E_DIFF");
        return;
    }
    g_probe_emu = &emu;
    for (const char* p = list; *p;) {
        char* end = nullptr;
        const uint32_t at = static_cast<uint32_t>(std::strtoul(p, &end, 16)) & ~3u;
        p = *end ? end + 1 : end;
        const uint32_t ins = emu.R32(at);
        const bool branch = ((ins >> 25) & 7) == 5, pcrel = ((ins >> 16) & 15) == 15 || (ins & 15) == 15 ||
                                                         ((ins >> 12) & 15) == 15;
        if (branch || pcrel || (ins >> 28) == 0xf) {
            LOGW("probe", "0x%08x: instruction 0x%08x uses pc or branches, not probed", at, ins);
            continue;
        }
        // Two consecutive thunk slots (within branch range of the code): svc, instruction, b back.
        char name[32];
        std::snprintf(name, sizeof name, "probe_%08x", at);
        const uint32_t t = emu.AddHostFunction(name, "", ProbeSlow);
        std::snprintf(name, sizeof name, "probe_%08x_b", at);
        const uint32_t t2 = emu.AddHostFunction(name, "", ProbeSlow);
        if (!t || t2 != t + 8) {
            LOGW("probe", "0x%08x: no room for a trampoline", at);
            continue;
        }
        emu.SetFastSvc((t - gmap::kThunkBase) / 8, ProbeFast);
        emu.W32(t, 0xEF000000u | ((t - gmap::kThunkBase) / 8));
        emu.W32(t + 4, ins);
        emu.W32(t + 8, 0xEA000000u | ((static_cast<int32_t>((at + 4) - (t + 8 + 8)) >> 2) & 0x00FFFFFFu));
        emu.W32(at, 0xEA000000u | ((static_cast<int32_t>(t - (at + 8)) >> 2) & 0x00FFFFFFu));
        g_probe_at[t + 4] = at;
        LOGI("probe", "0x%08x (0x%08x) -> trampoline 0x%08x", at, ins, t);
    }
}
}  // namespace

// The port's own game patches, in the declarative format of mods/<id>/patches.json (docs/MODDING.md):
// each one is refused when the original words differ (another build of the .s3e is left untouched).
constexpr const char* kPortCorePatches = R"({"patches": [
  {"name": "screen-fade-dt", "addr": "0x4a0101c0",
   "orig": ["e5943448", "e594144c", "e5942444", "e1a001c5", "e0010391", "e3530000", "e0232190"],
   "new":  ["bl host:fade_steps", "e5943448", "e594144c", "e5942444", "e0010391", "e3530000", "e0232190"]},
  {"name": "hud-counter-step", "addr": "0x4a08dfe4", "orig": ["e1500001", "e92d4010", "e1a04000"],
   "new": ["b host:hud_counter_step"]},
  {"name": "options-port-row", "addr": "0x4a08b8b8", "orig": ["ebfe153d"], "new": ["bl host:options_add_rows"]},
  {"name": "options-port-tap", "addr": "0x4a08d8e8", "orig": ["e1a04001"], "new": ["bl host:options_tap"]},
  {"name": "options-list-room", "addr": "0x4a08b4bc", "orig": ["e3a04028", "e3a0700a"], "new": ["e3a04048", "e3a07012"]},
  {"name": "options-list-room-lang", "addr": "0x4a08d768", "orig": ["e3a0402c", "e3a0700b"], "new": ["e3a0404c", "e3a07013"]}
]})";

void ApplyGamePatches(Emu& emu, bool pawnshop) {
    ApplyProbes(emu);
    ApplyFxTest(emu);
    ModsRegisterHostFn("fade_steps", FadeStepsSlow, FadeStepsFast);
    ModsRegisterHostFn("hud_counter_step", HudCounterStepSlow, HudCounterStepFast);
    ModsRegisterHostFn("options_add_rows", OptionsAddRowsSlow, nullptr);
    ModsRegisterHostFn("options_tap", OptionsTapSlow, OptionsTapFast);
    bool core = true;
    if (const char* e = std::getenv("S3E_GAME_PATCHES"); e && *e == '0') {
        LOGW("patch", "game patches disabled (S3E_GAME_PATCHES=0)");
        core = false;
    }
    ModsRegisterBuiltin("port-core", "Corre\xc3\xa7\xc3\xb5" "es do port",
                        "fade de tela e contador do HUD acima de 60 FPS, linha \"Configura\xc3\xa7\xc3\xb5" "es do port\" nas "
                        "Op\xc3\xa7\xc3\xb5" "es",
                        kPortCorePatches, core);
    ModsRegisterBuiltin("pawn-shop", "Loja de Penhores aberta",
                        "abre a Loja de Penhores e a carreira criminosa (pawnshop no sims3port.ini)",
                        kPawnShopPatches, pawnshop, "pawnshop");
}

}  // namespace s3e
