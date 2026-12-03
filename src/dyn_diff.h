// SPDX-License-Identifier: GPL-2.0-or-later
// Differential test of the dynarmic backend against Unicorn (S3E_DIFF=<ms>, needs S3E_CPU=dynarmic).
//
// Guest code between two SVCs is deterministic: time, input and files only reach it through HLE calls.
// So every <ms> (default 500), right after an HLE call returns, the guest registers and all guest memory
// are copied to a shadow arena. dynarmic runs on as usual; at the next SVC of the same nesting level the
// same segment is replayed by a private Unicorn (Cortex-A15, like the main Unicorn engine) on the shadow
// copy, and registers, NZCV and every byte of guest memory are compared.
// The replay also records each misaligned load/store (pc, instruction, size) and whether ARMv5's
// rotated-word semantics would have returned a different value (NOTES.md "Acessos desalinhados").
#pragma once

#include <cstdint>

namespace s3e {

class Emu;

class DynDiff {
public:
    static DynDiff* CreateFromEnv(Emu& emu);  // nullptr when S3E_DIFF is unset
    virtual ~DynDiff() = default;
    // At an SVC of `level`, before the HLE function runs (regs: r0-r15 with pc after the SVC).
    virtual void BeforeSvc(int level, const uint32_t* regs, uint32_t cpsr) = 0;
    // After the HLE function returned, before guest code resumes.
    virtual void AfterSvc(int level, const uint32_t* regs, uint32_t cpsr) = 0;
    virtual void Report() = 0;
};

}  // namespace s3e
