// SPDX-License-Identifier: GPL-2.0-or-later
// dynarmic vs Unicorn differential test (see dyn_diff.h).
#include "dyn_diff.h"

#include <unicorn/unicorn.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <map>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "emu.h"
#include "log.h"

namespace s3e {

namespace {
const int kRegs[16] = {UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2,  UC_ARM_REG_R3,  UC_ARM_REG_R4,  UC_ARM_REG_R5,
                       UC_ARM_REG_R6, UC_ARM_REG_R7, UC_ARM_REG_R8,  UC_ARM_REG_R9,  UC_ARM_REG_R10, UC_ARM_REG_R11,
                       UC_ARM_REG_R12, UC_ARM_REG_SP, UC_ARM_REG_LR, UC_ARM_REG_PC};

uint32_t Ror(uint32_t v, unsigned s) { return s ? (v >> s) | (v << (32 - s)) : v; }

struct Misaligned {
    uint32_t insn = 0;
    int size = 0;
    bool write = false;
    uint64_t count = 0;
    uint64_t v5_differs = 0;  // ARMv5 semantics would have produced a different result
    uint32_t last_addr = 0;
};

class Impl final : public DynDiff {
public:
    Impl(Emu& emu, uint32_t interval_ms) : emu_(emu), interval_ms_(interval_ms) {}
    ~Impl() override {
        if (uc_) uc_close(uc_);
        if (shadow_) VirtualFree(shadow_, 0, MEM_RELEASE);
    }

    bool Init() {
        shadow_ = static_cast<uint8_t*>(VirtualAlloc(nullptr, gmap::kSpaceSize, MEM_RESERVE, PAGE_NOACCESS));
        if (!shadow_ || uc_open(UC_ARCH_ARM, UC_MODE_ARM, &uc_) != UC_ERR_OK) return false;
        uc_ctl_set_cpu_model(uc_, UC_CPU_ARM_CORTEX_A15);
        uc_hook h;
        uc_hook_add(uc_, &h, UC_HOOK_INTR, reinterpret_cast<void*>(&Impl::OnIntr), this, 1, 0);
        uc_hook_add(uc_, &h, UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE, reinterpret_cast<void*>(&Impl::OnMem), this, 1,
                    0);
        uc_hook_add(uc_, &h, UC_HOOK_MEM_INVALID, reinterpret_cast<void*>(&Impl::OnInvalid), this, 1, 0);
        return true;
    }

    void BeforeSvc(int level, const uint32_t* regs, uint32_t cpsr) override {
        if (!pending_ || level != level_) return;
        pending_ = false;
        Compare(regs, cpsr);
    }

    void AfterSvc(int level, const uint32_t* regs, uint32_t cpsr) override {
        if (pending_) return;
        uint64_t now = Ms();
        if (now < next_ms_) return;
        next_ms_ = now + interval_ms_;
        SyncRegions();
        for (const auto& [a, n] : emu_.Regions()) std::memcpy(shadow_ + a, emu_.Host(a), n);
        std::memcpy(start_, regs, sizeof start_);
        start_cpsr_ = cpsr;
        level_ = level;
        pending_ = true;
    }

    void Report() override {
        LOGI("diff", "dynarmic vs Unicorn: %llu segments compared, %llu mismatching, %llu replay failures",
             static_cast<unsigned long long>(segments_), static_cast<unsigned long long>(bad_),
             static_cast<unsigned long long>(failed_));
        uint64_t total = 0, differs = 0;
        for (const auto& [pc, m] : misaligned_) total += m.count, differs += m.v5_differs;
        LOGI("diff", "misaligned accesses in replayed segments: %llu at %zu pc(s); ARMv5 semantics would differ "
             "in %llu", static_cast<unsigned long long>(total), misaligned_.size(),
             static_cast<unsigned long long>(differs));
        std::vector<std::pair<uint32_t, Misaligned>> v(misaligned_.begin(), misaligned_.end());
        std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.second.count > b.second.count; });
        for (size_t i = 0; i < v.size() && i < 25; ++i)
            LOGI("diff", "  pc 0x%08x insn 0x%08x %s%d  x%llu  v5-differs %llu  (e.g. addr 0x%08x)", v[i].first,
                 v[i].second.insn, v[i].second.write ? "store" : "load", v[i].second.size * 8,
                 static_cast<unsigned long long>(v[i].second.count),
                 static_cast<unsigned long long>(v[i].second.v5_differs), v[i].second.last_addr);
    }

private:
    static uint64_t Ms() {
        return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                         std::chrono::steady_clock::now().time_since_epoch())
                                         .count());
    }

    void SyncRegions() {
        for (const auto& [a, n] : emu_.Regions()) {
            if (mapped_.count(a)) continue;
            VirtualAlloc(shadow_ + a, n, MEM_COMMIT, PAGE_READWRITE);
            uc_mem_map_ptr(uc_, a, n, UC_PROT_ALL, shadow_ + a);
            mapped_[a] = n;
        }
    }

    void Compare(const uint32_t* dyn, uint32_t dyn_cpsr) {
        // Replay the segment on the shadow copy.
        uint32_t cur = 0;
        uc_reg_read(uc_, UC_ARM_REG_CPSR, &cur);
        uint32_t c = (cur & 0x000001DFu & ~0x20u) | (start_cpsr_ & 0xF8000000u);  // keep mode/I/F, take NZCVQ
        uc_reg_write(uc_, UC_ARM_REG_CPSR, &c);
        for (int i = 0; i < 15; ++i) uc_reg_write(uc_, kRegs[i], &start_[i]);
        hit_svc_ = false;
        replaying_ = true;
        uint32_t start = start_[15] | ((start_cpsr_ >> 5) & 1);
        uc_err e = uc_emu_start(uc_, start, 0xFFFFFFF0u, 10'000'000, 0);  // `until` never reached (NOTES.md)
        replaying_ = false;
        ++segments_;
        if (e != UC_ERR_OK || !hit_svc_) {
            ++failed_;
            LOGW("diff", "replay from pc 0x%08x did not reach the next SVC (%s)", start_[15], uc_strerror(e));
            return;
        }
        uint32_t ref[16], ref_cpsr = 0;
        for (int i = 0; i < 16; ++i) uc_reg_read(uc_, kRegs[i], &ref[i]);
        uc_reg_read(uc_, UC_ARM_REG_CPSR, &ref_cpsr);
        int diffs = 0;
        char buf[256];
        std::string what;
        for (int i = 0; i < 16; ++i)
            if (ref[i] != dyn[i]) {
                std::snprintf(buf, sizeof buf, " r%d dyn=%08x uc=%08x", i, dyn[i], ref[i]);
                what += buf;
                ++diffs;
            }
        if ((ref_cpsr ^ dyn_cpsr) & 0xF0000000u) {
            std::snprintf(buf, sizeof buf, " NZCV dyn=%x uc=%x", dyn_cpsr >> 28, ref_cpsr >> 28);
            what += buf;
            ++diffs;
        }
        int mem = 0;
        for (const auto& [a, n] : emu_.Regions()) {
            const uint8_t* live = emu_.Host(a);
            const uint8_t* sh = shadow_ + a;
            for (uint32_t off = 0; off < n; off += 0x1000) {
                if (std::memcmp(live + off, sh + off, 0x1000) == 0) continue;
                for (uint32_t w = 0; w < 0x1000; w += 4) {
                    uint32_t x, y;
                    std::memcpy(&x, live + off + w, 4);
                    std::memcpy(&y, sh + off + w, 4);
                    if (x == y) continue;
                    if (++mem <= 6) {
                        std::snprintf(buf, sizeof buf, " [%08x] dyn=%08x uc=%08x", a + off + w, x, y);
                        what += buf;
                    }
                }
            }
        }
        if (diffs || mem) {
            ++bad_;
            if (bad_ <= 40)
                LOGW("diff", "MISMATCH segment 0x%08x -> 0x%08x: %d reg, %d memory word(s):%s", start_[15], dyn[15],
                     diffs, mem, what.c_str());
        }
        if (segments_ % 20 == 0) Report();
    }

    static void OnIntr(uc_engine* uc, uint32_t, void* user) {
        static_cast<Impl*>(user)->hit_svc_ = true;
        uc_emu_stop(uc);
    }
    static bool OnInvalid(uc_engine* uc, int, uint64_t addr, int size, int64_t, void*) {
        uint32_t pc = 0;
        uc_reg_read(uc, UC_ARM_REG_PC, &pc);
        LOGW("diff", "replay: invalid access 0x%08llx size %d at pc 0x%08x", static_cast<unsigned long long>(addr),
             size, pc);
        return false;
    }
    static void OnMem(uc_engine* uc, int type, uint64_t addr64, int size, int64_t value, void* user) {
        const uint32_t addr = static_cast<uint32_t>(addr64);
        if (size <= 1 || (addr & static_cast<uint32_t>(size - 1)) == 0) return;
        if (size == 8 && (addr & 3) == 0) return;  // LDRD/STRD on a word boundary: fine on v5TE and v7
        auto* self = static_cast<Impl*>(user);
        uint32_t pc = 0;
        uc_reg_read(uc, UC_ARM_REG_PC, &pc);
        Misaligned& m = self->misaligned_[pc];
        m.insn = *reinterpret_cast<const uint32_t*>(self->shadow_ + pc);
        m.size = size;
        m.write = type == UC_MEM_WRITE;
        m.last_addr = addr;
        ++m.count;
        const uint8_t* mem = self->shadow_;
        if (m.write) {
            // ARMv5 STR/STRH ignore the low address bits: the data lands at the aligned address instead.
            ++m.v5_differs;
        } else if (size == 4) {
            uint32_t real, word;
            std::memcpy(&real, mem + addr, 4);
            std::memcpy(&word, mem + (addr & ~3u), 4);
            if (Ror(word, 8 * (addr & 3)) != real) ++m.v5_differs;
        } else {
            ++m.v5_differs;  // LDRH/LDRD misaligned: UNPREDICTABLE on ARMv5
        }
        (void)value;
    }

    Emu& emu_;
    uint32_t interval_ms_;
    uint8_t* shadow_ = nullptr;
    uc_engine* uc_ = nullptr;
    std::map<uint32_t, uint32_t> mapped_;
    bool pending_ = false, hit_svc_ = false, replaying_ = false;
    int level_ = 0;
    uint32_t start_[16] = {}, start_cpsr_ = 0;
    uint64_t next_ms_ = 0, segments_ = 0, bad_ = 0, failed_ = 0;
    std::map<uint32_t, Misaligned> misaligned_;
};
}  // namespace

DynDiff* DynDiff::CreateFromEnv(Emu& emu) {
    const char* e = std::getenv("S3E_DIFF");
    if (!e || !*e || *e == '0') return nullptr;
    uint32_t ms = static_cast<uint32_t>(std::strtoul(e, nullptr, 10));
    if (ms <= 1) ms = 500;
    auto* d = new Impl(emu, ms);
    if (!d->Init()) {
        LOGE("diff", "reference Unicorn setup failed");
        delete d;
        return nullptr;
    }
    LOGW("diff", "differential test on: every %u ms one SVC-to-SVC segment is replayed in Unicorn", ms);
    return d;
}

}  // namespace s3e
