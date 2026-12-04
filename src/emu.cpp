// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdio>
#include "emu.h"

#include <unicorn/unicorn.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <cinttypes>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "cpu_dynarmic.h"
#include "log.h"
#include "perf.h"

namespace s3e {

namespace {
const int kRegIds[17] = {UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2,  UC_ARM_REG_R3,  UC_ARM_REG_R4, UC_ARM_REG_R5,
                         UC_ARM_REG_R6, UC_ARM_REG_R7, UC_ARM_REG_R8,  UC_ARM_REG_R9,  UC_ARM_REG_R10, UC_ARM_REG_R11,
                         UC_ARM_REG_R12, UC_ARM_REG_SP, UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_CPSR};
constexpr uint32_t kPage = 0x1000;

struct GenEntry {
    const char* name;
    const char* ret;
    const char* args;
    const char* module;
};
const GenEntry kGenerated[] = {
#define IMPORT(n, r, a, m) {#n, r, a, m},
#include "generated/imports.inc"
#undef IMPORT
};
uint32_t RoundUp(uint32_t v, uint32_t a) { return (v + a - 1) & ~(a - 1); }
}  // namespace

std::map<std::string, HleFn>& HleRegistry() {
    static std::map<std::string, HleFn> registry;
    return registry;
}

uint32_t Call::stack_word(int k) const { return emu.R32(sp + 4 * k); }

Emu::Emu() = default;

Emu::~Emu() {
    delete dyn_;
    if (uc_) uc_close(uc_);
    if (base_) VirtualFree(base_, 0, MEM_RELEASE);
}

bool Emu::Init(std::string* err, bool force_unicorn) {
    // The whole 32-bit guest space (+64 KiB slack) is reserved, not just [0, kSpaceSize): dynarmic's
    // fastmem turns every guest access into a plain host access at base_ + addr, so no guest address may
    // land outside this reservation. Only regions Map()ped below kSpaceSize are ever committed.
    base_ = static_cast<uint8_t*>(VirtualAlloc(nullptr, (1ull << 32) + 0x10000, MEM_RESERVE, PAGE_NOACCESS));
    if (!base_) {
        *err = "VirtualAlloc reserve of guest space failed";
        return false;
    }
    uc_err e = uc_open(UC_ARCH_ARM, UC_MODE_ARM, &uc_);
    if (e != UC_ERR_OK) {
        *err = std::string("uc_open: ") + uc_strerror(e);
        return false;
    }
    // The game shipped as armeabi (ARMv5TE) but ran on ARMv7 phones; Cortex-A15 gives the same
    // unaligned-access semantics as those devices and keeps VFP/NEON available if anything probes it.
    uc_ctl_set_cpu_model(uc_, UC_CPU_ARM_CORTEX_A15);
    if (const char* mb = std::getenv("S3E_TCG_MB")) {  // debugging: JIT translation cache size
        uint32_t bytes = static_cast<uint32_t>(std::strtoul(mb, nullptr, 10)) << 20;
        uc_ctl_set_tcg_buffer_size(uc_, bytes);
        LOGI("emu", "TCG buffer %s MB", mb);
    }

    // CPU backend: dynarmic by default when built in (NOTES.md "dynarmic padrão"); Unicorn with
    // S3E_CPU=unicorn or --interp. Unicorn is always open: RefEngine / S3E_DIFF / profiling use it.
    {
        const char* c = std::getenv("S3E_CPU");
        const bool want_unicorn = force_unicorn || (c && std::strcmp(c, "unicorn") == 0);
#ifdef S3E_HAVE_DYNARMIC
        if (!want_unicorn) dyn_ = DynCpu::Create(*this);
#else
        if (c && std::strcmp(c, "dynarmic") == 0) LOGW("emu", "this build has no dynarmic; using Unicorn");
#endif
        LOGI("emu", "CPU backend: %s", dyn_ ? "dynarmic" : "Unicorn");
    }

    if (!Map(gmap::kScratch, gmap::kScratchSize, "scratch") ||
        !Map(gmap::kStackBase, gmap::kStackSize, "stack") || !Map(gmap::kHeapBase, gmap::kHeapSize, "heap") ||
        !Map(gmap::kThunkBase, gmap::kThunkSize, "thunks")) {
        *err = "mapping guest regions failed";
        return false;
    }
    free_[gmap::kHeapBase] = gmap::kHeapSize;

    // Return trap: an SVC with an out-of-range immediate; CallGuest runs until this address anyway.
    W32(gmap::kReturnTrap, 0xEF00FFFF);
    W32(gmap::kReturnTrap + 4, 0xEAFFFFFE);  // b .

    uc_hook h;
    uc_hook_add(uc_, &h, UC_HOOK_INTR, reinterpret_cast<void*>(&Emu::OnInterrupt), this, 1, 0);
    uc_hook_add(uc_, &h, UC_HOOK_MEM_INVALID, reinterpret_cast<void*>(&Emu::OnInvalidMem), this, 1, 0);
    // S3E_WATCH=<hex addr>: log every guest access to the 4-byte word containing it (Unicorn backend).
    if (const char* w = std::getenv("S3E_WATCH")) {
        uint32_t wa = static_cast<uint32_t>(std::strtoul(w, nullptr, 16)) & ~3u;
        uc_hook_add(uc_, &h, UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE, reinterpret_cast<void*>(&Emu::OnWatch), this, wa,
                    wa + 3);
        LOGI("emu", "watching 0x%08x", wa);
    }
    if (const char* p = std::getenv("S3E_PROFILE")) {
        profile_path_ = p;
        blocks_.reserve(1 << 16);
        uc_hook_add(uc_, &h, UC_HOOK_BLOCK, reinterpret_cast<void*>(&Emu::OnBlock), this, 1, 0);
        LOGI("emu", "block profiler on -> %s", p);
    }
    return true;
}

bool Emu::Map(uint32_t addr, uint32_t size, const char* what) {
    size = RoundUp(size, kPage);
    if (static_cast<uint64_t>(addr) + size > gmap::kSpaceSize || (addr & (kPage - 1))) {
        LOGE("emu", "map %s 0x%08x+0x%x out of guest space", what, addr, size);
        return false;
    }
    if (!VirtualAlloc(base_ + addr, size, MEM_COMMIT, PAGE_READWRITE)) {
        LOGE("emu", "commit %s 0x%08x+0x%x failed (%lu)", what, addr, size, GetLastError());
        return false;
    }
    uc_err e = uc_mem_map_ptr(uc_, addr, size, UC_PROT_ALL, base_ + addr);
    if (e != UC_ERR_OK) {
        LOGE("emu", "uc_mem_map_ptr %s 0x%08x+0x%x: %s", what, addr, size, uc_strerror(e));
        return false;
    }
    if (dyn_) dyn_->MapPages(addr, size);
    regions_.emplace_back(addr, size);
    LOGD("emu", "mapped %-8s 0x%08x-0x%08x", what, addr, addr + size);
    return true;
}

// Heuristic backtrace (S3E_WATCH_BT=1, S3E_PROBE): stack words that point just after a bl/blx inside the
// game's code (0x4a000000..). Frames of functions that keep lr in a register show up late or not at all.
void Emu::LogBacktrace(uint32_t sp) const {
    std::string out;
    int found = 0;
    for (uint32_t i = 0; i < 2048 && found < 24; ++i) {
        const uint32_t at = sp + 4 * i;
        if (!Valid(at, 4)) break;
        const uint32_t w = R32(at);
        if (w < 0x4a000004u || w >= 0x4a200000u || (w & 3) || !Valid(w - 4, 4)) continue;
        const uint32_t ins = R32(w - 4);
        const bool bl = (ins & 0x0f000000u) == 0x0b000000u, blx = (ins & 0x0ffffff0u) == 0x012fff30u;
        if (!bl && !blx) continue;
        char buf[48];
        std::snprintf(buf, sizeof buf, " sp+%x:%08x", 4 * i, w - 4);
        out += buf;
        ++found;
    }
    LOGI("bt", "%s", out.c_str());
}

bool Emu::Valid(uint32_t addr, uint32_t len) const {
    for (const auto& [a, s] : regions_)
        if (addr >= a && static_cast<uint64_t>(addr) + len <= static_cast<uint64_t>(a) + s) return true;
    return false;
}

std::string Emu::Str(uint32_t addr, size_t max) const {
    if (!addr || !Valid(addr)) return addr ? "<bad ptr>" : "<null>";
    std::string s;
    for (size_t i = 0; i < max && Valid(addr + static_cast<uint32_t>(i)); ++i) {
        char ch = static_cast<char>(base_[addr + i]);
        if (!ch) break;
        s.push_back(ch);
    }
    return s;
}

// ------------------------------------------------------------------------------------------------ heap
uint32_t Emu::Alloc(uint32_t size, uint32_t align) {
    if (size == 0) size = 1;
    size = RoundUp(size, 16);
    align = std::max<uint32_t>(align, 16);
    for (auto it = free_.begin(); it != free_.end(); ++it) {
        uint32_t start = it->first, len = it->second;
        uint32_t aligned = RoundUp(start, align);
        if (aligned - start + static_cast<uint64_t>(size) > len) continue;
        free_.erase(it);
        if (aligned > start) free_[start] = aligned - start;
        uint32_t end = aligned + size, fend = start + len;
        if (fend > end) free_[end] = fend - end;
        used_[aligned] = size;
        heap_used_ += size;
        std::memset(base_ + aligned, 0, size);
        return aligned;
    }
    LOGE("heap", "out of guest memory (request %u, used %u)", size, heap_used_);
    return 0;
}

void Emu::Free(uint32_t addr) {
    if (!addr) return;
    auto it = used_.find(addr);
    if (it == used_.end()) {
        LOGW("heap", "free of unknown block 0x%08x", addr);
        return;
    }
    uint32_t size = it->second;
    used_.erase(it);
    heap_used_ -= size;
    auto [ins, ok] = free_.emplace(addr, size);
    auto next = std::next(ins);
    if (next != free_.end() && ins->first + ins->second == next->first) {
        ins->second += next->second;
        free_.erase(next);
    }
    if (ins != free_.begin()) {
        auto prev = std::prev(ins);
        if (prev->first + prev->second == ins->first) {
            prev->second += ins->second;
            free_.erase(ins);
        }
    }
}

uint32_t Emu::AllocSize(uint32_t addr) const {
    auto it = used_.find(addr);
    return it == used_.end() ? 0 : it->second;
}

uint32_t Emu::Realloc(uint32_t addr, uint32_t size) {
    if (!addr) return Alloc(size);
    if (!size) {
        Free(addr);
        return 0;
    }
    uint32_t old = AllocSize(addr);
    if (old >= size) return addr;
    uint32_t n = Alloc(size);
    if (!n) return 0;
    std::memcpy(base_ + n, base_ + addr, old);
    Free(addr);
    return n;
}

uint32_t Emu::AllocString(const std::string& s) {
    uint32_t a = Alloc(static_cast<uint32_t>(s.size() + 1));
    if (a) std::memcpy(base_ + a, s.c_str(), s.size() + 1);
    return a;
}

uint32_t Emu::StaticString(const std::string& s) {
    auto it = interned_.find(s);
    if (it != interned_.end()) return it->second;
    uint32_t a;
    if (scratch_next_ + s.size() + 1 <= gmap::kScratch + gmap::kScratchSize) {
        a = scratch_next_;
        scratch_next_ = RoundUp(scratch_next_ + static_cast<uint32_t>(s.size()) + 1, 4);
        std::memcpy(base_ + a, s.c_str(), s.size() + 1);
    } else {
        a = AllocString(s);
    }
    interned_[s] = a;
    return a;
}

// ------------------------------------------------------------------------------------------------ CPU
uint32_t Emu::Reg(int r) const {
    if (dyn_) return dyn_->Reg(r);
    uint32_t v = 0;
    uc_reg_read(uc_, kRegIds[r], &v);
    return v;
}

void Emu::SetReg(int r, uint32_t v) {
    if (dyn_) return dyn_->SetReg(r, v);
    uc_reg_write(uc_, kRegIds[r], &v);
}

std::vector<uint32_t> Emu::SetupImports(const std::vector<std::string>& names) {
    std::vector<uint32_t> addrs;
    imports_.clear();
    // Never reallocate: Dispatch holds an Import& while HLE code may AddHostFunction().
    imports_.reserve((gmap::kReturnTrap - gmap::kThunkBase) / 8);
    for (uint32_t i = 0; i < names.size(); ++i) {
        uint32_t a = gmap::kThunkBase + i * 8;
        W32(a, 0xEF000000 | i);   // svc #i
        W32(a + 4, 0xE12FFF1E);   // bx lr
        Import imp;
        imp.name = names[i];
        imp.ret = "i";
        bool known = false;
        for (const GenEntry& g : kGenerated) {
            if (imp.name == g.name) {
                imp.ret = g.ret;
                imp.args = g.args;
                imp.module = g.module;
                known = true;
                break;
            }
        }
        if (!known) LOGW("emu", "import %s has no signature (args not decoded)", imp.name.c_str());
        auto it = HleRegistry().find(names[i]);
        if (it != HleRegistry().end()) imp.fn = it->second;
        imports_.push_back(imp);
        addrs.push_back(a);
    }
    return addrs;
}

uint64_t NowNs() {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                     std::chrono::steady_clock::now().time_since_epoch())
                                     .count());
}

uint32_t Emu::AddHostFunction(const std::string& name, const char* args, HleFn fn) {
    for (uint32_t i = 0; i < imports_.size(); ++i)
        if (imports_[i].name == name) return gmap::kThunkBase + i * 8;
    uint32_t i = static_cast<uint32_t>(imports_.size());
    uint32_t a = gmap::kThunkBase + i * 8;
    if (a + 8 > gmap::kReturnTrap || imports_.size() == imports_.capacity()) return 0;
    W32(a, 0xEF000000 | i);
    W32(a + 4, 0xE12FFF1E);
    Import imp;
    imp.name = name;
    imp.ret = "i";
    imp.args = args;
    imp.module = "ext";
    imp.fn = fn;
    imports_.push_back(imp);
    return a;
}

void Emu::OnInterrupt(uc_engine* uc, uint32_t intno, void* user) {
    auto* self = static_cast<Emu*>(user);
    uint32_t pc = 0, cpsr = 0;
    uc_reg_read(uc, UC_ARM_REG_PC, &pc);
    uc_reg_read(uc, UC_ARM_REG_CPSR, &cpsr);
    if (intno != 2 || (cpsr & 0x20)) {  // 2 = EXCP_SWI; trampolines are ARM code
        LOGE("emu", "unexpected exception %u at pc=0x%08x cpsr=0x%08x", intno, pc, cpsr);
        self->DumpState("exception");
        self->Stop(3);
        return;
    }
    uint32_t insn = self->R32(pc - 4);
    uint32_t idx = insn & 0x00FFFFFF;
    if (pc - 4 == gmap::kReturnTrap) {  // falling into the trap means an unbalanced return
        LOGE("emu", "guest returned through the return trap outside a host call");
        self->Stop(4);
        return;
    }
    self->HandleSvc(idx);
}

void Emu::HandleSvc(uint32_t idx) {
    if (idx >= imports_.size()) {
        LOGE("emu", "SVC #0x%x from guest code at pc=0x%08x (lr=0x%08x)", idx, Reg(15) - 4, Reg(14));
        Stop(5);
        return;
    }
    // Time spent in HLE (host) code, excluding guest code it calls back into (nested CallGuest).
    uint64_t t0 = NowNs(), n0 = nested_guest_ns_;
    dispatch_depth_++;
    Dispatch(idx);
    dispatch_depth_--;
    uint64_t spent = (NowNs() - t0) - (nested_guest_ns_ - n0);
    hle_ns_ += spent;
    if (idx < imports_.size()) imports_[idx].ns += spent;
    hle_calls_++;
}

bool Emu::OnInvalidMem(uc_engine* uc, int type, uint64_t addr, int size, int64_t value, void* user) {
    auto* self = static_cast<Emu*>(user);
    uint32_t pc = 0;
    uc_reg_read(uc, UC_ARM_REG_PC, &pc);
    LOGE("emu", "invalid memory access type=%d addr=0x%08" PRIx64 " size=%d value=0x%" PRIx64 " pc=0x%08x", type,
         addr, size, static_cast<uint64_t>(value), pc);
    self->DumpState("invalid memory");
    return false;
}

void Emu::Dispatch(uint32_t idx) {
    Import& imp = imports_[idx];
    imp.calls++;
    static const bool callers = std::getenv("S3E_CALLERS") != nullptr;
    if (callers) callers_[(static_cast<uint64_t>(idx) << 32) | Reg(14)]++;
    Call c{*this, idx, imp.name.c_str(), {}, 0, 0};
    // Decode arguments: AAPCS, 32-bit core registers r0-r3 then stack; 64-bit values in even pairs.
    uint32_t r[4] = {Reg(0), Reg(1), Reg(2), Reg(3)};
    uint32_t sp = Reg(13);
    c.sp = sp;
    int ncrn = 0;
    uint32_t nsaa = sp;
    for (char k : imp.args) {
        uint64_t v;
        if (k == 'l') {
            if (ncrn & 1) ncrn++;
            if (ncrn <= 2) {
                v = r[ncrn] | (static_cast<uint64_t>(r[ncrn + 1]) << 32);
                ncrn += 2;
            } else {
                ncrn = 4;
                nsaa = RoundUp(nsaa, 8);
                v = R32(nsaa) | (static_cast<uint64_t>(R32(nsaa + 4)) << 32);
                nsaa += 8;
            }
        } else if (ncrn < 4) {
            v = r[ncrn++];
        } else {
            v = R32(nsaa);
            nsaa += 4;
        }
        if (c.n < 16) c.a[c.n++] = v;
    }
    c.sp = nsaa;  // stack_word(0) = first stack word after the declared args

    uint64_t ret = 0;
    if (imp.fn) {
        if (GetLogLevel() >= LogLevel::Trace) {
            std::string s;
            for (int i = 0; i < c.n; ++i) {
                char b[32];
                std::snprintf(b, sizeof(b), "%s0x%" PRIx64, i ? ", " : "", c.a[i]);
                s += b;
            }
            LOGT("call", "%s(%s) lr=0x%08x", imp.name.c_str(), s.c_str(), Reg(14));
        }
        ret = imp.fn(c);
    } else {
        // Generic stub: log name + args the first few times, return 0.
        if (imp.calls <= 3 || GetLogLevel() >= LogLevel::Trace) {
            std::string s;
            for (int i = 0; i < c.n; ++i) {
                char b[96];
                char k = imp.args[i];
                if (k == 's')
                    std::snprintf(b, sizeof(b), "%s\"%s\"", i ? ", " : "", Str(c.u(i), 64).c_str());
                else if (k == 'f')
                    std::snprintf(b, sizeof(b), "%s%g", i ? ", " : "", c.f(i));
                else
                    std::snprintf(b, sizeof(b), "%s0x%" PRIx64, i ? ", " : "", c.a[i]);
                s += b;
            }
            LOGW("stub", "%s(%s) -> 0  [lr=0x%08x, call #%llu]", imp.name.c_str(), s.c_str(), Reg(14),
                 static_cast<unsigned long long>(imp.calls));
        }
    }
    if (imp.ret.empty() || imp.ret == "v") return;
    SetReg(0, static_cast<uint32_t>(ret));
    if (imp.ret == "l") SetReg(1, static_cast<uint32_t>(ret >> 32));
}

uint32_t Emu::CallGuest(uint32_t addr, const std::vector<uint32_t>& args, uint32_t* hi) {
    PerfAdd(kPfGuestCalls);
    if (dyn_) {
        // Each nesting level runs on its own Jit, so the interrupted level needs no save/restore.
        const bool nested = depth_ > 0;
        uint32_t sp = nested ? Reg(13) : gmap::kStackBase + gmap::kStackSize;
        sp = (sp - 64) & ~7u;
        size_t nstack = args.size() > 4 ? args.size() - 4 : 0;
        sp -= static_cast<uint32_t>(RoundUp(static_cast<uint32_t>(nstack * 4), 8));
        dyn_->Enter();
        for (size_t i = 0; i < args.size(); ++i) {
            if (i < 4) SetReg(static_cast<int>(i), args[i]);
            else W32(sp + static_cast<uint32_t>((i - 4) * 4), args[i]);
        }
        SetReg(13, sp);
        SetReg(14, gmap::kReturnTrap);
        depth_++;
        uint64_t g0 = dispatch_depth_ ? NowNs() : 0;
        bool ok = dyn_->Run(addr);
        if (dispatch_depth_) nested_guest_ns_ += NowNs() - g0;
        depth_--;
        uint32_t r0 = Reg(0);
        if (hi) *hi = Reg(1);
        dyn_->Leave();
        if (!ok && !stopping_) {
            LOGE("emu", "guest call 0x%08x did not return", addr);
            stopping_ = true;
        }
        if (stopping_ && nested) dyn_->HaltAll();
        return r0;
    }
    uc_context* saved = nullptr;
    const bool nested = depth_ > 0;
    if (nested) {
        uc_context_alloc(uc_, &saved);
        uc_context_save(uc_, saved);
    }
    uint32_t sp = nested ? Reg(13) : gmap::kStackBase + gmap::kStackSize;
    sp = (sp - 64) & ~7u;  // keep away from the interrupted frame, 8-byte aligned (AAPCS)
    size_t nstack = args.size() > 4 ? args.size() - 4 : 0;
    sp -= static_cast<uint32_t>(RoundUp(static_cast<uint32_t>(nstack * 4), 8));
    for (size_t i = 0; i < args.size(); ++i) {
        if (i < 4)
            SetReg(static_cast<int>(i), args[i]);
        else
            W32(sp + static_cast<uint32_t>((i - 4) * 4), args[i]);
    }
    SetReg(13, sp);
    SetReg(14, gmap::kReturnTrap);
    // Thumb targets: uc_emu_start takes the start address with bit 0 selecting Thumb.
    depth_++;
    uint64_t g0 = dispatch_depth_ ? NowNs() : 0;
    uc_err e = uc_emu_start(uc_, addr, gmap::kReturnTrap, 0, 0);
    if (dispatch_depth_) nested_guest_ns_ += NowNs() - g0;
    depth_--;
    uint32_t r0 = Reg(0);
    if (hi) *hi = Reg(1);
    if (e != UC_ERR_OK) {
        LOGE("emu", "guest call 0x%08x failed: %s", addr, uc_strerror(e));
        DumpState("guest call");
        stopping_ = true;
    }
    if (nested) {
        uc_context_restore(uc_, saved);
        uc_context_free(saved);
        if (stopping_) uc_emu_stop(uc_);
    }
    return r0;
}

int Emu::Run(uint32_t entry) {
    uint32_t r0 = CallGuest(entry, {});
    LOGI("emu", "entry returned %d", static_cast<int>(r0));
    return stopping_ ? exit_code_ : static_cast<int>(r0);
}

void Emu::Stop(int exit_code) {
    stopping_ = true;
    exit_code_ = exit_code;
    if (dyn_) dyn_->HaltAll();
    else uc_emu_stop(uc_);
}

void Emu::DumpState(const char* why) const {
    LOGE("emu", "--- CPU state (%s) ---", why);
    for (int i = 0; i < 16; i += 4)
        LOGE("emu", "r%-2d=%08x r%-2d=%08x r%-2d=%08x r%-2d=%08x", i, Reg(i), i + 1, Reg(i + 1), i + 2, Reg(i + 2),
             i + 3, Reg(i + 3));
    LOGE("emu", "cpsr=%08x", Reg(16));
    uint32_t sp = Reg(13);
    if (Valid(sp, 32))
        LOGE("emu", "stack: %08x %08x %08x %08x %08x %08x %08x %08x", R32(sp), R32(sp + 4), R32(sp + 8),
             R32(sp + 12), R32(sp + 16), R32(sp + 20), R32(sp + 24), R32(sp + 28));
    if (Valid(sp, 4)) LogBacktrace(sp);
}

void Emu::OnWatch(void* uc, int type, uint64_t addr, int size, int64_t value, void* user) {
    auto* self = static_cast<Emu*>(user);
    uint32_t pc = 0, lr = 0, v = 0;
    uc_reg_read(static_cast<uc_engine*>(uc), UC_ARM_REG_PC, &pc);
    uc_reg_read(static_cast<uc_engine*>(uc), UC_ARM_REG_LR, &lr);
    if (type == UC_MEM_READ) std::memcpy(&v, self->base_ + addr, std::min(size, 4));
    else v = static_cast<uint32_t>(value);
    static int n = 0;
    if (++n <= 50)
        LOGI("watch", "%s%d [0x%08x] = 0x%x  pc=0x%08x insn=0x%08x lr=0x%08x", type == UC_MEM_READ ? "read" : "write",
             size * 8, static_cast<uint32_t>(addr), v, pc, self->R32(pc), lr);
}

void Emu::OnBlock(void* uc, uint64_t addr, uint32_t size, void* user) {
    auto* self = static_cast<Emu*>(user);
    uint32_t cpsr = 0;
    uc_reg_read(static_cast<uc_engine*>(uc), UC_ARM_REG_CPSR, &cpsr);
    auto& b = self->blocks_[static_cast<uint32_t>(addr) | ((cpsr >> 5) & 1)];
    b.size = size;
    b.count++;
}

// "addr(|1 = thumb) size count" per line, hottest (count*size) first; top 30 to the log.
void Emu::WriteProfile() const {
    if (profile_path_.empty()) return;
    std::vector<std::pair<uint32_t, BlockStat>> v(blocks_.begin(), blocks_.end());
    std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) {
        return a.second.count * a.second.size > b.second.count * b.second.size;
    });
    uint64_t total = 0;
    for (const auto& e : v) total += e.second.count * e.second.size;
    if (FILE* f = std::fopen(profile_path_.c_str(), "w")) {
        for (const auto& e : v)
            std::fprintf(f, "%08x %u %llu\n", e.first, e.second.size, static_cast<unsigned long long>(e.second.count));
        std::fclose(f);
    }
    LOGI("prof", "%zu blocks, %llu bytes executed", v.size(), static_cast<unsigned long long>(total));
    for (size_t i = 0; i < v.size() && i < 30; ++i)
        LOGI("prof", "  %08x %s size %3u x %10llu  %5.2f%%", v[i].first & ~1u, (v[i].first & 1) ? "T" : "A",
             v[i].second.size, static_cast<unsigned long long>(v[i].second.count),
             100.0 * v[i].second.count * v[i].second.size / std::max<uint64_t>(total, 1));
}

void Emu::DumpStats() const {
    std::vector<const Import*> v;
    for (const auto& i : imports_)
        if (i.calls) v.push_back(&i);
    std::sort(v.begin(), v.end(), [](const Import* a, const Import* b) { return a->calls > b->calls; });
    LOGI("stats", "imports called: %zu / %zu", v.size(), imports_.size());
    if (!callers_.empty()) {
        std::vector<std::pair<uint64_t, uint64_t>> cs(callers_.begin(), callers_.end());
        std::sort(cs.begin(), cs.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
        for (size_t k = 0; k < cs.size() && k < 400; ++k)
            LOGI("stats", "  caller %10llu  %-28s lr=0x%08x", static_cast<unsigned long long>(cs[k].second),
                 imports_[cs[k].first >> 32].name.c_str(), static_cast<uint32_t>(cs[k].first));
    }
    for (const Import* i : v)
        LOGI("stats", "  %10llu  %s%s", static_cast<unsigned long long>(i->calls), i->name.c_str(),
             i->fn ? "" : "  (stub)");
}

}  // namespace s3e
