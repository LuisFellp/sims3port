// SPDX-License-Identifier: GPL-2.0-or-later
// Guest ARM CPU (Unicorn), flat host-backed guest memory, import trampolines and guest calls.
// Architecture modeled on LeithSilver/mgsm (cpu_unicorn.cpp / runtime.cpp, GPL-2.0-or-later).
#pragma once

#include <cstdint>
#include <cstring>
#include <map>
#include <unordered_map>
#include <string>
#include <vector>

struct uc_struct;
typedef struct uc_struct uc_engine;

namespace s3e {

// Guest address map (see NOTES.md "Mapa de memória guest").
namespace gmap {
constexpr uint32_t kSpaceSize = 0x60000000;   // host reservation covers guest [0, kSpaceSize)
constexpr uint32_t kScratch = 0x00010000;      // small host-owned guest scratch (strings, structs)
constexpr uint32_t kScratchSize = 0x00100000;
constexpr uint32_t kStackBase = 0x01000000;    // main guest stack [base, base+size), grows down
constexpr uint32_t kStackSize = 0x00800000;
constexpr uint32_t kHeapBase = 0x10000000;     // guest heap arena (s3eMalloc, host allocations)
constexpr uint32_t kHeapSize = 0x20000000;     // 512 MB
constexpr uint32_t kThunkBase = 0x49F00000;    // import trampolines: SVC #idx; BX LR (8 bytes each)
constexpr uint32_t kThunkSize = 0x00010000;
constexpr uint32_t kReturnTrap = kThunkBase + kThunkSize - 0x10;  // LR for host->guest calls
}  // namespace gmap

class Emu;
class DynCpu;  // cpu_dynarmic.h

// Arguments of one import call, decoded from r0-r3/stack per the import's arg kinds (AAPCS soft-float).
struct Call {
    Emu& emu;
    uint32_t index;          // import index
    const char* name;
    uint64_t a[16];          // one entry per declared parameter (64-bit kinds use the whole value)
    int n;
    uint32_t sp;             // guest SP at the call (stack args start here)

    uint32_t u(int i) const { return static_cast<uint32_t>(a[i]); }
    int32_t i(int i) const { return static_cast<int32_t>(a[i]); }
    float f(int i) const { float v; uint32_t w = u(i); std::memcpy(&v, &w, 4); return v; }
    uint64_t u64(int i) const { return a[i]; }
    // Extra stack word beyond the declared parameters (variadic / undeclared 5th args).
    uint32_t stack_word(int k) const;
};

using HleFn = uint64_t (*)(Call& c);

uint64_t NowNs();  // steady clock, ns

struct Import {
    std::string name;
    std::string ret;    // return kind: v i u p s f x l
    std::string args;   // arg kinds
    std::string module;
    HleFn fn = nullptr;
    uint64_t calls = 0;
    uint64_t ns = 0;    // host time in this import (excluding nested guest code)
};

// Registry of HLE implementations by import name (filled by static registrars in hle/*.cpp).
std::map<std::string, HleFn>& HleRegistry();
struct HleRegistrar {
    HleRegistrar(const char* name, HleFn fn) { HleRegistry()[name] = fn; }
};
#define HLE(fname)                                                                \
    static uint64_t hle_##fname(::s3e::Call& c);                                  \
    static ::s3e::HleRegistrar hle_reg_##fname(#fname, &hle_##fname);             \
    static uint64_t hle_##fname([[maybe_unused]] ::s3e::Call& c)

class Emu {
public:
    Emu();
    ~Emu();
    bool Init(std::string* err, bool force_unicorn = false);

    // --- memory -----------------------------------------------------------------------------------
    bool Map(uint32_t addr, uint32_t size, const char* what);
    uint8_t* Host(uint32_t addr) const { return base_ + addr; }
    template <typename T> T* Ptr(uint32_t addr) const { return addr ? reinterpret_cast<T*>(base_ + addr) : nullptr; }
    bool Valid(uint32_t addr, uint32_t len = 1) const;
    uint32_t R32(uint32_t addr) const { uint32_t v; std::memcpy(&v, base_ + addr, 4); return v; }
    void W32(uint32_t addr, uint32_t v) { std::memcpy(base_ + addr, &v, 4); }
    uint16_t R16(uint32_t addr) const { uint16_t v; std::memcpy(&v, base_ + addr, 2); return v; }
    void W16(uint32_t addr, uint16_t v) { std::memcpy(base_ + addr, &v, 2); }
    std::string Str(uint32_t addr, size_t max = 4096) const;
    uint32_t ToGuest(const void* host) const {
        return static_cast<uint32_t>(static_cast<const uint8_t*>(host) - base_);
    }

    // Guest heap (first-fit, coalescing; metadata kept host-side).
    uint32_t Alloc(uint32_t size, uint32_t align = 16);
    uint32_t Realloc(uint32_t addr, uint32_t size);
    void Free(uint32_t addr);
    uint32_t AllocSize(uint32_t addr) const;
    uint32_t HeapUsed() const { return heap_used_; }
    uint32_t AllocString(const std::string& s);   // NUL-terminated copy on the guest heap
    // Strings that live forever (s3eDeviceGetString, glGetString...): interned in guest memory.
    uint32_t StaticString(const std::string& s);

    // --- CPU --------------------------------------------------------------------------------------
    uint32_t Reg(int r) const;            // 0-15, 16 = CPSR
    void SetReg(int r, uint32_t v);
    // Run guest code at addr (bit 0 = Thumb) with up to 4 register args + optional stack args; returns r0
    // (r1 in *hi). Re-entrant from inside HLE handlers (nested uc_emu_start).
    uint32_t CallGuest(uint32_t addr, const std::vector<uint32_t>& args, uint32_t* hi = nullptr);
    // Start the program at entry with the main stack; returns when it returns or Stop() is called.
    int Run(uint32_t entry);
    void Stop(int exit_code);
    bool Stopped() const { return stopping_; }
    int ExitCode() const { return exit_code_; }

    // --- imports ----------------------------------------------------------------------------------
    // Creates a trampoline for each import; returns guest addresses (index-aligned with imports).
    std::vector<uint32_t> SetupImports(const std::vector<std::string>& names);
    // Extra guest-callable host function (extension tables): returns its trampoline address.
    uint32_t AddHostFunction(const std::string& name, const char* args, HleFn fn);
    // Fast path for tiny leaf HLE functions (soft-float): the CPU backend calls fn directly on the
    // guest registers r0..r15 (results in r0/r1) with no timing, argument decoding or logging.
    // Used by the dynarmic backend only; Unicorn keeps the normal dispatch.
    using FastSvc = void (*)(uint32_t* regs);
    void SetFastSvc(uint32_t idx, FastSvc fn) {
        if (fast_svc_.size() <= idx) fast_svc_.resize(idx + 1, nullptr);
        fast_svc_[idx] = fn;
    }
    FastSvc FastSvcAt(uint32_t idx) const { return idx < fast_svc_.size() ? fast_svc_[idx] : nullptr; }
    void CountFastCall(uint32_t idx) { ++imports_[idx].calls; }
    const std::vector<Import>& Imports() const { return imports_; }
    void DumpStats() const;
    // Profiling counters (overlay): HLE host time (ns, excluding nested guest code) and HLE calls.
    uint64_t HleNs() const { return hle_ns_; }
    uint64_t HleCalls() const { return hle_calls_; }
    void DumpState(const char* why) const;
    // Heuristic call chain: stack words just after a bl/blx in the game code (S3E_WATCH_BT, S3E_PROBE).
    void LogBacktrace(uint32_t sp) const;

    uc_engine* uc() const { return uc_; }
    // S3E_CPU=dynarmic: guest code runs on the dynarmic JIT instead of Unicorn.
    bool UsingDynarmic() const { return dyn_ != nullptr; }
    const char* CpuName() const { return dyn_ ? "DYNARMIC" : "UNICORN"; }
    // Import trampoline `svc #idx` reached (either backend): run the HLE function.
    void HandleSvc(uint32_t idx);
    const std::vector<std::pair<uint32_t, uint32_t>>& Regions() const { return regions_; }

private:
    static void OnInterrupt(uc_engine* uc, uint32_t intno, void* user);
    static bool OnInvalidMem(uc_engine* uc, int type, uint64_t addr, int size, int64_t value, void* user);
    void Dispatch(uint32_t idx);

    uc_engine* uc_ = nullptr;
    DynCpu* dyn_ = nullptr;
    uint8_t* base_ = nullptr;
    std::vector<std::pair<uint32_t, uint32_t>> regions_;
    std::vector<Import> imports_;
    std::vector<FastSvc> fast_svc_;
    uint64_t hle_ns_ = 0, hle_calls_ = 0, nested_guest_ns_ = 0;
    int dispatch_depth_ = 0;
    std::map<uint64_t, uint64_t> callers_;
    // S3E_PROFILE=<file>: per-block execution counts (key = addr | thumb), written at exit.
    struct BlockStat {
        uint32_t size = 0;
        uint64_t count = 0;
    };
    std::unordered_map<uint32_t, BlockStat> blocks_;
    std::string profile_path_;
    static void OnBlock(void* uc, uint64_t addr, uint32_t size, void* user);
    static void OnWatch(void* uc, int type, uint64_t addr, int size, int64_t value, void* user);
public:
    void WriteProfile() const;
private:  // (import idx << 32 | lr) -> calls, with S3E_CALLERS

    std::map<uint32_t, uint32_t> free_;    // addr -> size
    std::map<uint32_t, uint32_t> used_;    // addr -> size
    uint32_t heap_used_ = 0;
    std::map<std::string, uint32_t> interned_;
    uint32_t scratch_next_ = gmap::kScratch;

    int depth_ = 0;
    bool stopping_ = false;
    int exit_code_ = 0;
};

}  // namespace s3e
