// SPDX-License-Identifier: GPL-2.0-or-later
// A second, independent Unicorn engine over the same guest memory, used as the reference in
// differential tests (soft-float HLE, recompiled code). It is never nested inside the main engine's
// uc_emu_start: Unicorn 2.1.4 crashed in tb_gen_code under millions of nested runs (NOTES.md).
#pragma once

#include <cstdint>

namespace s3e {

class Emu;

class RefEngine {
public:
    bool Init(Emu& emu);
    // Runs guest code at addr with r0-r3 = args until it returns; returns r0 (r1 in *hi).
    // Import thunks reached on the way run their HLE function with r0-r3 as arguments.
    uint32_t Call(uint32_t addr, uint32_t a0, uint32_t a1, uint32_t a2 = 0, uint32_t a3 = 0, uint32_t* hi = nullptr);
    bool ok() const { return uc_ != nullptr; }

private:
    static void OnInterrupt(void* uc, uint32_t intno, void* user);
    Emu* emu_ = nullptr;
    void* uc_ = nullptr;
    uint32_t stack_top_ = 0;
};

}  // namespace s3e
