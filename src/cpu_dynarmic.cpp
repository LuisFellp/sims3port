// SPDX-License-Identifier: GPL-2.0-or-later
// dynarmic A32 backend for Emu (see cpu_dynarmic.h).
#include "cpu_dynarmic.h"

#include <algorithm>
#include <array>
#include <functional>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>

#include <dynarmic/interface/A32/a32.h>
#include <dynarmic/interface/A32/config.h>

#include "dyn_diff.h"
#include "emu.h"
#include "log.h"

namespace s3e {

namespace {
using Dynarmic::HaltReason;
namespace A32 = Dynarmic::A32;

constexpr HaltReason kHaltReturned = HaltReason::UserDefined2;  // reached gmap::kReturnTrap
constexpr HaltReason kHaltStop = HaltReason::UserDefined1;      // Emu::Stop / error
constexpr int kMaxDepth = 64;
constexpr uint32_t kReturnTrapSvc = 0xFFFF;  // Emu::Init writes `svc #0xffff` at kReturnTrap

class Impl;

// S3E_UNALIGNED=log|v5: misaligned accesses go through the callbacks (detect_misaligned_access_via_page_table)
// and are counted for the whole run; "v5" also applies ARMv5 semantics (LDR rotates the aligned word,
// STR/STRH/LDRH ignore the low bits). dynarmic itself has no such option: like Unicorn's Cortex-A15 it
// always does the real misaligned access (ARMv6+/v7 behaviour, which the phones running the game had).
enum class Unaligned { kOff, kLog, kV5 };
Unaligned g_unaligned = Unaligned::kOff;
uint64_t g_misaligned[2][9] = {};  // [write][size]
std::map<uint32_t, uint64_t> g_misaligned_addr;
// S3E_WATCH=<hex>: the 4-byte word's page is left out of the page table (and fastmem is off), so its
// accesses reach the callbacks, which log writes (and reads with S3E_WATCH_READS=1) with r0-r5 and lr.
// dynarmic does not update PC before a memory callback: pc is the start of the block at best.
uint32_t g_watch = 0;
bool g_watch_reads = false;
// S3E_WATCH_TEXT=<ascii>: no fixed address; guest memory is searched every 2^18 SVCs for the text as
// UTF-16LE (the game's string format) and the first hit becomes the watched word (reads included).
std::string g_watch_text;

struct Callbacks final : A32::UserCallbacks {
    Impl* cpu = nullptr;
    Emu* emu = nullptr;
    int level = 0;

    template <typename T> T Read(uint32_t a);
    template <typename T> void Write(uint32_t a, T v);
    template <typename T> void LogWatch(const char* what, uint32_t a, size_t n, T v);
    uint8_t MemoryRead8(uint32_t a) override { return Read<uint8_t>(a); }
    uint16_t MemoryRead16(uint32_t a) override { return Read<uint16_t>(a); }
    uint32_t MemoryRead32(uint32_t a) override { return Read<uint32_t>(a); }
    uint64_t MemoryRead64(uint32_t a) override { return Read<uint64_t>(a); }
    void MemoryWrite8(uint32_t a, uint8_t v) override { Write(a, v); }
    void MemoryWrite16(uint32_t a, uint16_t v) override { Write(a, v); }
    void MemoryWrite32(uint32_t a, uint32_t v) override { Write(a, v); }
    void MemoryWrite64(uint32_t a, uint64_t v) override { Write(a, v); }
    void InterpreterFallback(uint32_t pc, size_t n) override;
    void CallSVC(uint32_t swi) override;
    void ExceptionRaised(uint32_t pc, A32::Exception e) override;
    void AddTicks(uint64_t) override {}
    uint64_t GetTicksRemaining() override { return ~0ull >> 1; }
};

class Impl final : public DynCpu {
public:
    explicit Impl(Emu& emu) : emu_(emu) {
        pages_ = std::make_unique<std::array<uint8_t*, A32::UserConfig::NUM_PAGE_TABLE_ENTRIES>>();
        pages_->fill(nullptr);
        diff_.reset(DynDiff::CreateFromEnv(emu));
        if (const char* u = std::getenv("S3E_UNALIGNED")) {
            g_unaligned = std::strcmp(u, "v5") == 0 ? Unaligned::kV5 : Unaligned::kLog;
            LOGW("dynarmic", "misaligned accesses: %s", g_unaligned == Unaligned::kV5 ? "ARMv5 semantics" : "counted");
        }
        // S3E_DYN_FASTMEM=0 / S3E_DYN_ABSPT=0 turn the fast memory paths off; S3E_DYN_UNSAFE=1 enables
        // dynarmic's unsafe FP/monitor optimizations (NOTES.md "Meta 144 FPS").
        auto flag = [](const char* n, bool def) {
            const char* v = std::getenv(n);
            return v ? (*v && *v != '0') : def;
        };
        fastmem_ = flag("S3E_DYN_FASTMEM", true);
        if (const char* w = std::getenv("S3E_WATCH")) {
            g_watch = static_cast<uint32_t>(std::strtoul(w, nullptr, 16)) & ~3u;
            g_watch_reads = flag("S3E_WATCH_READS", false);
            fastmem_ = false;
            LOGI("dynarmic", "watching 0x%08x (fastmem off)", g_watch);
        }
        if (const char* t = std::getenv("S3E_WATCH_TEXT"); t && *t) {
            for (const char* c = t; *c; ++c) g_watch_text += {*c, static_cast<char>(0)};
            g_watch_reads = true;
            fastmem_ = false;
            LOGI("dynarmic", "searching memory for the text \"%s\" to watch it (fastmem off)", t);
        }
        absolute_ = flag("S3E_DYN_ABSPT", true);
        unsafe_ = flag("S3E_DYN_UNSAFE", false);
        LOGI("dynarmic", "fastmem %s, absolute page table %s, unsafe optimizations %s", fastmem_ ? "on" : "off",
             absolute_ ? "on" : "off", unsafe_ ? "on" : "off");
        if (const char* a = std::getenv("S3E_DYN_ARCH")) arch_ = std::atoi(a) == 5 ? A32::ArchVersion::v5TE
                                                                : std::atoi(a) == 6 ? A32::ArchVersion::v6K
                                                                                    : A32::ArchVersion::v7;
    }

    void MapPages(uint32_t addr, uint32_t size) override {
        // absolute_offset_page_table: entry + full address (the guest space is linear, so every mapped
        // page's entry is the base); otherwise entry + page offset.
        for (uint32_t p = addr >> 12; p < (addr + size) >> 12; ++p)
            (*pages_)[p] = (g_watch && p == g_watch >> 12) ? nullptr : absolute_ ? emu_.Host(0) : emu_.Host(p << 12);
    }
    uint32_t Reg(int r) const override {
        const int l = cur_ < 0 ? 0 : cur_;  // after the top level returned: its final state
        if (!jits_[l]) return 0;
        const A32::Jit& j = *jits_[l];
        return r < 16 ? j.Regs()[r] : j.Cpsr();
    }
    void SetReg(int r, uint32_t v) override {
        const int l = cur_ < 0 ? 0 : cur_;
        if (!jits_[l]) return;
        A32::Jit& j = *jits_[l];
        if (r < 16) j.Regs()[r] = v;
        else j.SetCpsr(v);
    }
    void Enter() override {
        int next = cur_ + 1;
        if (next >= kMaxDepth) {
            LOGE("dynarmic", "guest call nesting deeper than %d", kMaxDepth);
            std::abort();
        }
        if (!jits_[next]) {
            cbs_[next].cpu = this;
            cbs_[next].emu = &emu_;
            cbs_[next].level = next;
            A32::UserConfig c;
            c.callbacks = &cbs_[next];
            c.arch_version = arch_;
            c.page_table = pages_.get();
            c.absolute_offset_page_table = absolute_;
            c.enable_cycle_counting = false;
            // fastmem: guest address -> base + addr directly; a fault (unmapped page) makes dynarmic
            // recompile that block with the page-table path, which then reaches our callbacks.
            if (fastmem_ && g_unaligned == Unaligned::kOff)
                c.fastmem_pointer = reinterpret_cast<uintptr_t>(emu_.Host(0));
            if (unsafe_) {
                c.unsafe_optimizations = true;
                c.optimizations = Dynarmic::all_safe_optimizations | Dynarmic::OptimizationFlag::Unsafe_IgnoreGlobalMonitor |
                                  Dynarmic::OptimizationFlag::Unsafe_UnfuseFMA | Dynarmic::OptimizationFlag::Unsafe_ReducedErrorFP |
                                  Dynarmic::OptimizationFlag::Unsafe_InaccurateNaN;
            }
            if (g_unaligned != Unaligned::kOff) c.detect_misaligned_access_via_page_table = 16 | 32 | 64;
            c.code_cache_size = next == 0 ? 96u << 20 : 16u << 20;
            jits_[next] = std::make_unique<A32::Jit>(c);
            LOGI("dynarmic", "JIT level %d created", next);
        }
        cur_ = next;
    }
    void Leave() override { --cur_; }
    bool Run(uint32_t addr) override {
        A32::Jit& j = *jits_[cur_];
        j.Regs()[15] = addr & ~1u;
        j.SetCpsr((addr & 1) ? 0x30 : 0x10);  // user mode, ARM/Thumb
        active_.fetch_add(1);
        bool ok = false;
        for (;;) {
            HaltReason hr = j.Run();
            if (Dynarmic::Has(hr, kHaltReturned)) { ok = true; break; }
            if (Dynarmic::Has(hr, kHaltStop) || emu_.Stopped()) break;
            // Other halt reasons (cache invalidation requests) just resume.
        }
        active_.fetch_sub(1);
        return ok;
    }
    void HaltAll() override {
        for (int i = 0; i <= cur_ && i < kMaxDepth; ++i)
            if (jits_[i]) jits_[i]->HaltExecution(kHaltStop);
    }
    uint64_t Svcs() const override { return svcs_; }

    ~Impl() override {
        if (diff_) diff_->Report();
        if (g_unaligned != Unaligned::kOff) {
            LOGI("dynarmic", "misaligned accesses (whole run): load16 %llu load32 %llu load64 %llu, store16 %llu "
                 "store32 %llu store64 %llu, %zu distinct addresses",
                 static_cast<unsigned long long>(g_misaligned[0][2]), static_cast<unsigned long long>(g_misaligned[0][4]),
                 static_cast<unsigned long long>(g_misaligned[0][8]), static_cast<unsigned long long>(g_misaligned[1][2]),
                 static_cast<unsigned long long>(g_misaligned[1][4]), static_cast<unsigned long long>(g_misaligned[1][8]),
                 g_misaligned_addr.size());
            int k = 0;
            for (const auto& [a, n] : g_misaligned_addr)
                if (++k <= 20) LOGI("dynarmic", "  addr 0x%08x x%llu", a, static_cast<unsigned long long>(n));
        }
    }
    void ScanWatchText() {
        const std::boyer_moore_horspool_searcher srch(g_watch_text.begin(), g_watch_text.end());
        for (const auto& [a, n] : emu_.Regions()) {
            if (a >= 0x4a000000u) continue;  // code and data image
            const char* b = reinterpret_cast<const char*>(emu_.Host(a));
            const char* hit = std::search(b, b + n, srch);
            if (hit == b + n) continue;
            const uint32_t at = a + static_cast<uint32_t>(hit - b);
            g_watch = at & ~3u;
            (*pages_)[g_watch >> 12] = nullptr;
            LOGI("watch", "text found at 0x%08x: watching 0x%08x", at, g_watch);
            return;
        }
    }
    void HaltCurrent(int level, HaltReason hr) { jits_[level]->HaltExecution(hr); }
    A32::Jit& JitAt(int level) { return *jits_[level]; }
    std::unique_ptr<DynDiff> diff_;
    uint64_t svcs_ = 0;

private:
    Emu& emu_;
    bool fastmem_ = true, absolute_ = true, unsafe_ = false;
    A32::ArchVersion arch_ = A32::ArchVersion::v7;  // same semantics as Unicorn's Cortex-A15 model
    std::unique_ptr<std::array<uint8_t*, A32::UserConfig::NUM_PAGE_TABLE_ENTRIES>> pages_;
    std::array<std::unique_ptr<A32::Jit>, kMaxDepth> jits_{};
    std::array<Callbacks, kMaxDepth> cbs_{};
    int cur_ = -1;
    std::atomic<int> active_{0};
};

uint32_t Ror32(uint32_t v, unsigned s) { return s ? (v >> s) | (v << (32 - s)) : v; }
bool Misaligned(uint32_t a, size_t n) { return n > 1 && (n == 8 ? (a & 3) != 0 : (a & (n - 1)) != 0); }

// Reached for pages missing from the page table (unmapped guest memory) and, with S3E_UNALIGNED, for
// misaligned accesses.
template <typename T> void Callbacks::LogWatch(const char* what, uint32_t a, size_t n, T v) {
    const auto& r = cpu->JitAt(level).Regs();
    LOGI("watch", "%s%zu [0x%08x] = 0x%llx  pc~0x%08x lr=0x%08x r0=%08x r1=%08x r2=%08x r3=%08x r4=%08x r5=%08x",
         what, n * 8, a, static_cast<unsigned long long>(v), r[15], r[14], r[0], r[1], r[2], r[3], r[4], r[5]);
    static const bool bt = std::getenv("S3E_WATCH_BT") != nullptr;
    if (bt) emu->LogBacktrace(r[13]);
}
template <typename T> T Callbacks::Read(uint32_t a) {
    T v{};
    if (g_unaligned != Unaligned::kOff && Misaligned(a, sizeof(T))) {
        ++g_misaligned[0][sizeof(T)];
        if (g_misaligned_addr.size() < 4096) ++g_misaligned_addr[a];
        if (g_unaligned == Unaligned::kV5 && emu->Valid(a & ~3u, 4)) {
            if constexpr (sizeof(T) == 4) return Ror32(emu->R32(a & ~3u), 8 * (a & 3));
            if constexpr (sizeof(T) == 2) return static_cast<T>(emu->R16(a & ~1u));
        }
    }
    if (emu->Valid(a, sizeof(T))) {
        std::memcpy(&v, emu->Host(a), sizeof(T));
        if (g_watch_reads && a < g_watch + 4 && a + sizeof(T) > g_watch) LogWatch("read", a, sizeof(T), v);
        return v;
    }
    LOGE("dynarmic", "invalid read%zu at 0x%08x (pc=0x%08x)", sizeof(T) * 8, a, emu->Reg(15));
    emu->DumpState("invalid memory");
    emu->Stop(6);
    return v;
}
template <typename T> void Callbacks::Write(uint32_t a, T v) {
    if (g_unaligned != Unaligned::kOff && Misaligned(a, sizeof(T))) {
        ++g_misaligned[1][sizeof(T)];
        if (g_misaligned_addr.size() < 4096) ++g_misaligned_addr[a];
        if (g_unaligned == Unaligned::kV5 && sizeof(T) <= 4) a &= ~static_cast<uint32_t>(sizeof(T) - 1);
    }
    if (emu->Valid(a, sizeof(T))) {
        std::memcpy(emu->Host(a), &v, sizeof(T));
        if (g_watch && a < g_watch + 4 && a + sizeof(T) > g_watch) LogWatch("write", a, sizeof(T), v);
        return;
    }
    LOGE("dynarmic", "invalid write%zu at 0x%08x (pc=0x%08x)", sizeof(T) * 8, a, emu->Reg(15));
    emu->DumpState("invalid memory");
    emu->Stop(6);
}

void Callbacks::CallSVC(uint32_t swi) {
    // dynarmic has already set PC to the instruction after the SVC (a32_exception_generating.cpp).
    DynDiff* diff = cpu->diff_.get();
    if (Emu::FastSvc f = emu->FastSvcAt(swi); f && !diff) {  // soft-float etc.: no exit bookkeeping
        f(cpu->JitAt(level).Regs().data());
        emu->CountFastCall(swi);
        return;
    }
    if (diff) {
        A32::Jit& j = cpu->JitAt(level);
        diff->BeforeSvc(level, j.Regs().data(), j.Cpsr());
    }
    if (swi == kReturnTrapSvc) {
        cpu->HaltCurrent(level, kHaltReturned);
        return;
    }
    ++cpu->svcs_;
    if (!g_watch_text.empty() && !g_watch && (cpu->svcs_ & 0x3ffff) == 0) cpu->ScanWatchText();
    emu->HandleSvc(swi);
    if (diff && !emu->Stopped()) {
        A32::Jit& j = cpu->JitAt(level);
        diff->AfterSvc(level, j.Regs().data(), j.Cpsr());
    }
}

void Callbacks::InterpreterFallback(uint32_t pc, size_t n) {
    LOGE("dynarmic", "no translation for %zu instruction(s) at 0x%08x (insn 0x%08x)", n, pc, emu->R32(pc));
    emu->DumpState("dynarmic fallback");
    emu->Stop(7);
}

void Callbacks::ExceptionRaised(uint32_t pc, A32::Exception e) {
    LOGE("dynarmic", "exception %d at 0x%08x (insn 0x%08x)", static_cast<int>(e), pc, emu->R32(pc));
    emu->DumpState("dynarmic exception");
    emu->Stop(3);
}
}  // namespace

DynCpu* DynCpu::Create(Emu& emu) { return new Impl(emu); }

}  // namespace s3e
