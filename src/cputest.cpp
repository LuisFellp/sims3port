// SPDX-License-Identifier: GPL-2.0-or-later
// `sims3port --cputest`: single-instruction semantic tests run on Unicorn (Cortex-A15), dynarmic with
// ArchVersion v5TE and dynarmic with v7, focused on the cases where ARMv5TE and ARMv6+/v7 differ.
// Expected ARMv5TE/ARM9 values come from docs/kb/armv5-vs-dynarmic.md (melonDS / DeSmuME / ARM ARM);
// the game itself is checked separately by S3E_DIFF / S3E_UNALIGNED (NOTES.md).
#include <unicorn/unicorn.h>

#include <dynarmic/interface/A32/a32.h>
#include <dynarmic/interface/A32/config.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace s3e {

namespace {
namespace A32 = Dynarmic::A32;

constexpr uint32_t kBase = 0x10000, kSize = 0x10000;
constexpr uint32_t kCode = 0x10000;   // test code (ARM), followed by `svc #0`
constexpr uint32_t kThumb = 0x11000;  // interworking target
constexpr uint32_t kData = 0x18000;   // 16 data words
constexpr uint32_t kSvc = 0xEF000000;
constexpr uint32_t kN = 1u << 31, kZ = 1u << 30, kC = 1u << 29, kV = 1u << 28, kQ = 1u << 27;

struct Expect {
    int reg;  // 0-14, 16 = flags (NZCVQ bits), 100+i = data word i
    uint32_t v;
};
struct Test {
    const char* name;
    std::vector<uint32_t> code;
    std::vector<std::pair<int, uint32_t>> init;  // reg -> value (16 = flags)
    std::vector<Expect> v5;                       // expected ARMv5TE / ARM9 result
    const char* note;
};

struct State {
    uint32_t r[16] = {};
    uint32_t flags = 0;
    uint32_t data[16] = {};
    std::string error;
};

const uint32_t kDataInit[16] = {0x44332211, 0x88776655, 0xCCBBAA99, 0x00FFEEDD, 0x10111213, 0x14151617,
                                0x18191A1B, 0x1C1D1E1F, 0, 0, 0, 0, 0, 0, 0, 0};

void Layout(uint8_t* mem, const Test& t) {
    std::memset(mem, 0, kSize);
    for (size_t i = 0; i < t.code.size(); ++i) std::memcpy(mem + (kCode - kBase) + 4 * i, &t.code[i], 4);
    uint32_t svc = kSvc;
    std::memcpy(mem + (kCode - kBase) + 4 * t.code.size(), &svc, 4);
    // Interworking target: as Thumb "movs r2,#1; svc #0" (0x2201, 0xDF00); read as ARM the first word is
    // `svcle` (skipped: flags are set so LE is false), then "mov r2,#2; svc #0".
    const uint32_t tgt[3] = {0xDF002201u, 0xE3A02002u, kSvc};
    std::memcpy(mem + (kThumb - kBase), tgt, sizeof tgt);
    std::memcpy(mem + (kData - kBase), kDataInit, sizeof kDataInit);
}

uint32_t InitReg(const Test& t, int r, uint32_t def) {
    for (const auto& [k, v] : t.init)
        if (k == r) return v;
    return def;
}

// ---------------------------------------------------------------------------------------- Unicorn
State RunUnicorn(const Test& t) {
    State s;
    std::vector<uint8_t> mem(kSize);
    Layout(mem.data(), t);
    uc_engine* uc = nullptr;
    uc_open(UC_ARCH_ARM, UC_MODE_ARM, &uc);
    uc_ctl_set_cpu_model(uc, UC_CPU_ARM_CORTEX_A15);
    uc_mem_map_ptr(uc, kBase, kSize, UC_PROT_ALL, mem.data());
    uc_hook h;
    uc_hook_add(uc, &h, UC_HOOK_INTR, reinterpret_cast<void*>(+[](uc_engine* u, uint32_t, void*) { uc_emu_stop(u); }),
                nullptr, 1, 0);
    uint32_t cpsr = 0;
    uc_reg_read(uc, UC_ARM_REG_CPSR, &cpsr);
    cpsr = (cpsr & 0x07FFFFFFu & ~0x20u) | InitReg(t, 16, 0);
    uc_reg_write(uc, UC_ARM_REG_CPSR, &cpsr);
    const int ids[15] = {UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2,  UC_ARM_REG_R3,  UC_ARM_REG_R4,
                         UC_ARM_REG_R5, UC_ARM_REG_R6, UC_ARM_REG_R7,  UC_ARM_REG_R8,  UC_ARM_REG_R9,
                         UC_ARM_REG_R10, UC_ARM_REG_R11, UC_ARM_REG_R12, UC_ARM_REG_SP, UC_ARM_REG_LR};
    for (int i = 0; i < 15; ++i) {
        uint32_t v = InitReg(t, i, i == 13 ? kData + 0x40 : 0);
        uc_reg_write(uc, ids[i], &v);
    }
    uc_err e = uc_emu_start(uc, kCode, 0xFFFFFFF0u, 1'000'000, 64);
    if (e != UC_ERR_OK) s.error = uc_strerror(e);
    for (int i = 0; i < 15; ++i) uc_reg_read(uc, ids[i], &s.r[i]);
    uc_reg_read(uc, UC_ARM_REG_CPSR, &cpsr);
    s.flags = cpsr & 0xF8000000u;
    std::memcpy(s.data, mem.data() + (kData - kBase), sizeof s.data);
    uc_close(uc);
    return s;
}

// --------------------------------------------------------------------------------------- dynarmic
struct TestCb final : A32::UserCallbacks {
    uint8_t* mem = nullptr;
    A32::Jit* jit = nullptr;
    std::string error;
    bool Ok(uint32_t a, size_t n) const { return a >= kBase && a + n <= kBase + kSize; }
    template <typename T> T Rd(uint32_t a) {
        T v{};
        if (Ok(a, sizeof v)) std::memcpy(&v, mem + (a - kBase), sizeof v);
        else Fail("read outside test memory");
        return v;
    }
    template <typename T> void Wr(uint32_t a, T v) {
        if (Ok(a, sizeof v)) std::memcpy(mem + (a - kBase), &v, sizeof v);
        else Fail("write outside test memory");
    }
    void Fail(const std::string& why) {
        if (error.empty()) error = why;
        jit->HaltExecution();
    }
    uint8_t MemoryRead8(uint32_t a) override { return Rd<uint8_t>(a); }
    uint16_t MemoryRead16(uint32_t a) override { return Rd<uint16_t>(a); }
    uint32_t MemoryRead32(uint32_t a) override { return Rd<uint32_t>(a); }
    uint64_t MemoryRead64(uint32_t a) override { return Rd<uint64_t>(a); }
    void MemoryWrite8(uint32_t a, uint8_t v) override { Wr(a, v); }
    void MemoryWrite16(uint32_t a, uint16_t v) override { Wr(a, v); }
    void MemoryWrite32(uint32_t a, uint32_t v) override { Wr(a, v); }
    void MemoryWrite64(uint32_t a, uint64_t v) override { Wr(a, v); }
    void InterpreterFallback(uint32_t pc, size_t) override {
        char b[64];
        std::snprintf(b, sizeof b, "interpreter fallback at %08x", pc);
        Fail(b);
    }
    void CallSVC(uint32_t) override { jit->HaltExecution(); }
    void ExceptionRaised(uint32_t pc, A32::Exception e) override {
        static const char* names[] = {"Undefined", "Unpredictable", "DecodeError", "SendEvent", "SendEventLocal",
                                      "WFI", "WFE", "Yield", "Breakpoint", "PLD", "PLDW", "PLI", "NoExecute"};
        char b[96];
        int k = static_cast<int>(e);
        std::snprintf(b, sizeof b, "%s exception at %08x", k >= 0 && k < 13 ? names[k] : "?", pc);
        Fail(b);
    }
    void AddTicks(uint64_t) override {}
    uint64_t GetTicksRemaining() override { return 1000; }
};

State RunDynarmic(const Test& t, A32::ArchVersion arch) {
    State s;
    std::vector<uint8_t> mem(kSize);
    Layout(mem.data(), t);
    TestCb cb;
    cb.mem = mem.data();
    A32::UserConfig c;
    c.callbacks = &cb;
    c.arch_version = arch;
    c.enable_cycle_counting = false;
    c.code_cache_size = 4u << 20;
    A32::Jit jit(c);
    cb.jit = &jit;
    for (int i = 0; i < 15; ++i) jit.Regs()[i] = InitReg(t, i, i == 13 ? kData + 0x40 : 0);
    jit.Regs()[15] = kCode;
    jit.SetCpsr(0x10 | InitReg(t, 16, 0));
    for (int guard = 0; guard < 4; ++guard) {  // a halt without SVC (e.g. cache maintenance): resume
        jit.Run();
        if (!cb.error.empty()) break;
        uint32_t pc = jit.Regs()[15];
        uint32_t prev = 0;
        if (pc >= kBase + 4 && pc <= kBase + kSize) std::memcpy(&prev, mem.data() + (pc - 4 - kBase), 4);
        if ((prev & 0x0F000000u) == 0x0F000000u || (jit.Cpsr() & 0x20)) break;  // stopped at an SVC
    }
    s.error = cb.error;
    for (int i = 0; i < 15; ++i) s.r[i] = jit.Regs()[i];
    s.flags = jit.Cpsr() & 0xF8000000u;
    std::memcpy(s.data, mem.data() + (kData - kBase), sizeof s.data);
    return s;
}

std::string Hex(uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof b, "%08x", v);
    return b;
}
uint32_t Get(const State& s, int k) { return k == 16 ? s.flags : k >= 100 ? s.data[k - 100] : s.r[k]; }
std::string KeyName(int k) {
    if (k == 16) return "NZCVQ";
    if (k >= 100) return "[data+" + std::to_string(4 * (k - 100)) + "]";
    return "r" + std::to_string(k);
}

std::vector<Test> Tests() {
    const uint32_t D = kData;
    return {
        // ---- misaligned loads/stores (ARMv5: LDR rotates the aligned word; STR/STRH/LDRH ignore low bits)
        {"LDR r0,[r1] addr+1", {0xE5910000}, {{1, D + 1}}, {{0, 0x11443322}}, "v7: 0x55443322 (real misaligned)"},
        {"LDR r0,[r1] addr+2", {0xE5910000}, {{1, D + 2}}, {{0, 0x22114433}}, "v7: 0x66554433"},
        {"LDR r0,[r1] addr+3", {0xE5910000}, {{1, D + 3}}, {{0, 0x33221144}}, "v7: 0x77665544"},
        {"LDRH r0,[r1] addr+1", {0xE1D100B0}, {{1, D + 1}}, {{0, 0x00002211}}, "ARM9 aligns; v7: 0x3322"},
        {"LDRSH r0,[r1] addr+1", {0xE1D100F0}, {{1, D + 1}}, {{0, 0x00002211}}, "ARM9 aligns; v7: 0x3322"},
        {"STR r0,[r1] addr+1", {0xE5810000}, {{0, 0xDEADBEEF}, {1, D + 1}}, {{100, 0xDEADBEEF}, {101, 0x88776655}},
         "v7: [0]=adbeef11 [4]=887766de"},
        {"STRH r0,[r1] addr+1", {0xE1C100B0}, {{0, 0xDEADBEEF}, {1, D + 1}}, {{100, 0x4433BEEF}},
         "v7: [0]=44beef11"},
        // ---- LDM/STM with the base in the list (GBATEK: ARMv5 LDM writes back unless Rb is the last of
        // several; ARMv5 STM always stores the old base). ARMv7: UNPREDICTABLE / UNKNOWN.
        {"LDMIA r0!,{r0,r1} (base first)", {0xE8B00003}, {{0, D}}, {{0, D + 8}, {1, 0x88776655}}, ""},
        {"LDMIA r1!,{r0,r1} (base last)", {0xE8B10003}, {{1, D}}, {{0, 0x44332211}, {1, 0x88776655}}, ""},
        {"LDMIA r0!,{r0} (only reg)", {0xE8B00001}, {{0, D}}, {{0, D + 4}}, ""},
        {"STMIA r0!,{r0,r1} (base first)", {0xE8A00003}, {{0, D + 0x20}, {1, 0x12345678}},
         {{0, D + 0x28}, {108, D + 0x20}, {109, 0x12345678}}, ""},
        {"STMIA r1!,{r0,r1} (base not first)", {0xE8A10003}, {{0, 0x12345678}, {1, D + 0x20}},
         {{1, D + 0x28}, {108, 0x12345678}, {109, D + 0x20}}, "ARMv4 stores the new base"},
        // ---- interworking: r2 = 1 means the target ran as Thumb, 2 as ARM
        {"MOV pc,r0 (r0 odd)", {0xE1A0F000}, {{0, kThumb | 1}}, {{2, 2}}, "ARMv7 ALUWritePC interworks: r2=1"},
        {"LDR pc,[r1] (odd value)", {0xE591F000}, {{1, D + 0x30}, {16, 0}}, {{2, 1}}, "needs [D+0x30]=target|1"},
        {"BLX r0 (thumb)", {0xE12FFF30}, {{0, kThumb | 1}}, {{2, 1}, {14, kCode + 4}}, ""},
        {"LDMIA r1,{pc} (odd value)", {0xE8918000}, {{1, D + 0x30}}, {{2, 1}}, "v5T: LDM pc interworks"},
        // ---- DSP extension (ARMv5TE)
        {"QADD r0,r1,r2 saturate", {0xE1020051}, {{1, 0x7FFFFFFF}, {2, 1}}, {{0, 0x7FFFFFFF}, {16, kQ}}, ""},
        {"QSUB r0,r1,r2 saturate", {0xE1220051}, {{1, 0x80000000}, {2, 1}}, {{0, 0x80000000}, {16, kQ}}, ""},
        {"QDADD r0,r1,r2 (doubling sat)", {0xE1420051}, {{1, 0}, {2, 0x40000000}}, {{0, 0x7FFFFFFF}, {16, kQ}}, ""},
        {"QDSUB r0,r1,r2 (doubling sat)", {0xE1620051}, {{1, 0}, {2, 0x40000000}}, {{0, 0x80000001}, {16, kQ}}, ""},
        {"SMLABB r0,r1,r2,r3 overflow->Q", {0xE1003281}, {{1, 0x8000}, {2, 0x8000}, {3, 0x40000000}},
         {{0, 0x80000000}, {16, kQ}}, ""},
        {"SMULBB r0,r1,r2", {0xE1600281}, {{1, 0x8000}, {2, 0x8000}}, {{0, 0x40000000}}, ""},
        {"SMULWB r0,r1,r2", {0xE12002A1}, {{1, 0x7FFFFFFF}, {2, 0x8000}}, {{0, 0xC0000000}}, ""},
        {"SMLALBB r0,r1,r2,r3", {0xE1410382}, {{0, 0xFFFFFFFF}, {1, 0}, {2, 0x7FFF}, {3, 2}},
         {{0, 0x0000FFFD}, {1, 1}}, ""},
        // ---- CLZ, multiply flags, shifts
        {"CLZ r0,r1 (0)", {0xE16F0F11}, {{1, 0}}, {{0, 32}}, ""},
        {"CLZ r0,r1 (0x10000)", {0xE16F0F11}, {{1, 0x10000}}, {{0, 15}}, ""},
        {"MULS r0,r1,r2 keeps C,V", {0xE0100291}, {{1, 3}, {2, 5}, {16, kC | kV}}, {{0, 15}, {16, kC | kV}},
         "v4: C unpredictable"},
        {"UMULLS r0,r1,r2,r3 keeps C,V", {0xE0910392}, {{2, 0xFFFFFFFF}, {3, 2}, {16, kC | kV}},
         {{0, 0xFFFFFFFE}, {1, 1}, {16, kC | kV}}, ""},
        {"MOVS r0,r1,LSL r2 (32)", {0xE1B00211}, {{1, 1}, {2, 32}}, {{0, 0}, {16, kZ | kC}}, ""},
        {"MOVS r0,r1,LSR r2 (33)", {0xE1B00231}, {{1, 0x80000000}, {2, 33}}, {{0, 0}, {16, kZ}}, ""},
        {"MOVS r0,r1,RRX", {0xE1B00061}, {{1, 3}, {16, kC}}, {{0, 0x80000001}, {16, kN | kC}}, ""},
        {"SWP r0,r1,[r2]", {0xE1020091}, {{1, 0xCAFEBABE}, {2, D}}, {{0, 0x44332211}, {100, 0xCAFEBABE}}, ""},
    };
}
}  // namespace

int RunCpuTests() {
    std::vector<Test> tests = Tests();
    int fail_v5 = 0, diverge = 0;
    std::printf("%-36s %-10s %-10s %-10s %-10s  %s\n", "test", "expect v5", "unicorn", "dyn v5TE", "dyn v7", "");
    for (Test& t : tests) {
        // data word 12 (D+0x30) = Thumb target, used by the LDR pc / LDM pc tests.
        const bool needs_target = std::strstr(t.name, "(odd value)") != nullptr;
        State u, d5, d7;
        if (needs_target) {
            // Patch through the init list: put the target in r12 and prepend "str r12,[r1]".
            Test t2 = t;
            t2.code.insert(t2.code.begin(), 0xE581C000);  // str r12, [r1]
            t2.init.push_back({12, kThumb | 1});
            u = RunUnicorn(t2);
            d5 = RunDynarmic(t2, A32::ArchVersion::v5TE);
            d7 = RunDynarmic(t2, A32::ArchVersion::v7);
        } else {
            u = RunUnicorn(t);
            d5 = RunDynarmic(t, A32::ArchVersion::v5TE);
            d7 = RunDynarmic(t, A32::ArchVersion::v7);
        }
        bool first = true;
        bool any_div = false;
        for (const Expect& e : t.v5) {
            uint32_t a = Get(u, e.reg), b = Get(d5, e.reg), c = Get(d7, e.reg);
            bool ok5 = b == e.v;
            if (!ok5) ++fail_v5;
            if (a != b || b != c) any_div = true;
            std::printf("%-36s %-6s=%s %s%s %s%s %s%s  %s\n", first ? t.name : "", KeyName(e.reg).c_str(),
                        Hex(e.v).c_str(), Hex(a).c_str(), a == e.v ? " " : "*", Hex(b).c_str(), ok5 ? " " : "*",
                        Hex(c).c_str(), c == e.v ? " " : "*", first ? t.note : "");
            first = false;
        }
        if (!u.error.empty()) std::printf("%-36s   unicorn: %s\n", "", u.error.c_str());
        if (!d5.error.empty()) std::printf("%-36s   dyn v5TE: %s\n", "", d5.error.c_str());
        if (!d7.error.empty()) std::printf("%-36s   dyn v7: %s\n", "", d7.error.c_str());
        diverge += any_div;
    }
    std::printf("\n%zu tests; dynarmic v5TE differs from the ARMv5 expectation in %d value(s); "
                "%d test(s) where the three engines disagree.  (* = differs from expected ARMv5)\n",
                tests.size(), fail_v5, diverge);
    return 0;
}

}  // namespace s3e
