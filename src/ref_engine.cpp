// SPDX-License-Identifier: GPL-2.0-or-later
#include "ref_engine.h"

#include <unicorn/unicorn.h>

#include "emu.h"
#include "log.h"

namespace s3e {

namespace {
constexpr uint32_t kRefStackSize = 0x40000;
}

bool RefEngine::Init(Emu& emu) {
    emu_ = &emu;
    uc_engine* uc = nullptr;
    if (uc_open(UC_ARCH_ARM, UC_MODE_ARM, &uc) != UC_ERR_OK) return false;
    uc_ctl_set_cpu_model(uc, UC_CPU_ARM_CORTEX_A15);
    for (const auto& [a, sz] : emu.Regions()) {
        if (uc_mem_map_ptr(uc, a, sz, UC_PROT_ALL, emu.Host(a)) != UC_ERR_OK) {
            LOGE("ref", "map 0x%08x+0x%x failed", a, sz);
            uc_close(uc);
            return false;
        }
    }
    // Private stack in a hole of the guest address space (writes there never touch guest memory).
    for (uint32_t base = 0xF0000000u; base >= 0x80000000u; base -= 0x01000000u) {
        if (uc_mem_map(uc, base, kRefStackSize, UC_PROT_READ | UC_PROT_WRITE) == UC_ERR_OK) {
            stack_top_ = base + kRefStackSize;
            break;
        }
    }
    if (!stack_top_) {
        uc_close(uc);
        return false;
    }
    uc_hook h;
    uc_hook_add(uc, &h, UC_HOOK_INTR, reinterpret_cast<void*>(&RefEngine::OnInterrupt), this, 1, 0);
    uc_ = uc;
    LOGI("ref", "reference engine ready (stack 0x%08x)", stack_top_ - kRefStackSize);
    return true;
}

void RefEngine::OnInterrupt(void* ucp, uint32_t, void* user) {
    auto* self = static_cast<RefEngine*>(user);
    auto* uc = static_cast<uc_engine*>(ucp);
    uint32_t pc = 0;
    uc_reg_read(uc, UC_ARM_REG_PC, &pc);
    if (pc - 4 == gmap::kReturnTrap) {  // returned to the trap: done (see Call)
        uc_emu_stop(uc);
        return;
    }
    uint32_t idx = self->emu_->R32(pc - 4) & 0x00FFFFFF;
    const auto& imps = self->emu_->Imports();
    if (idx >= imps.size() || !imps[idx].fn) {
        LOGW("ref", "reference run reached import #%u without HLE; stopping", idx);
        uc_emu_stop(uc);
        return;
    }
    ::s3e::Call c{*self->emu_, idx, imps[idx].name.c_str(), {}, 4, 0};
    for (int i = 0; i < 4; ++i) {
        uint32_t v = 0;
        uc_reg_read(uc, UC_ARM_REG_R0 + i, &v);
        c.a[i] = v;
    }
    uint32_t r0 = static_cast<uint32_t>(imps[idx].fn(c));
    uc_reg_write(uc, UC_ARM_REG_R0, &r0);
}

uint32_t RefEngine::Call(uint32_t addr, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t* hi) {
    auto* uc = static_cast<uc_engine*>(uc_);
    uint32_t regs[4] = {a0, a1, a2, a3};
    for (int i = 0; i < 4; ++i) uc_reg_write(uc, UC_ARM_REG_R0 + i, &regs[i]);
    uint32_t sp = stack_top_ - 16, lr = gmap::kReturnTrap, cpsr = 0x1d3;  // SVC mode, ARM, IRQs off
    uc_reg_write(uc, UC_ARM_REG_CPSR, &cpsr);
    uc_reg_write(uc, UC_ARM_REG_SP, &sp);
    uc_reg_write(uc, UC_ARM_REG_LR, &lr);
    // Stop through the trap's SVC instead of `until`: Unicorn invalidates the TB at `until` after
    // every uc_emu_start, so millions of calls kept regenerating it until the code cache filled,
    // and Unicorn 2.1.4 crashed in tb_gen_code on that flush. kNoExit is never executed.
    constexpr uint64_t kNoExit = 0xFFFFFFF0u;
    uc_err e = uc_emu_start(uc, addr, kNoExit, 0, 0);
    if (e != UC_ERR_OK) LOGW("ref", "reference run at 0x%08x: %s", addr, uc_strerror(e));
    uint32_t r0 = 0, r1 = 0;
    uc_reg_read(uc, UC_ARM_REG_R0, &r0);
    uc_reg_read(uc, UC_ARM_REG_R1, &r1);
    if (hi) *hi = r1;
    return r0;
}

}  // namespace s3e
