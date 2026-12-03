// SPDX-License-Identifier: GPL-2.0-or-later
// Optional guest CPU backend on the dynarmic A32 JIT (azahar-emu fork, 0BSD; docs/kb/arm-on-x64.md).
// Selected with S3E_CPU=dynarmic. Unicorn stays the default and the reference (RefEngine, --interp).
//
// dynarmic's Jit::Run is not re-entrant, so each guest-call nesting level (HLE -> CallGuest -> HLE ...)
// gets its own Jit (same idea as dima-xd/armbat). All Jits share one page table over the flat guest
// arena (Emu::Host), so memory is never copied.
#pragma once

#include <cstdint>

namespace s3e {

class Emu;

class DynCpu {
public:
    // nullptr if dynarmic was not built in (S3E_DYNARMIC=OFF) or setup failed.
    static DynCpu* Create(Emu& emu);
    virtual ~DynCpu() = default;

    virtual void MapPages(uint32_t addr, uint32_t size) = 0;
    // Registers of the innermost active level (0-15, 16 = CPSR).
    virtual uint32_t Reg(int r) const = 0;
    virtual void SetReg(int r, uint32_t v) = 0;
    // Enter a new nesting level; registers then refer to it until Leave().
    virtual void Enter() = 0;
    virtual void Leave() = 0;
    // Run the current level from pc = addr (bit 0 = Thumb) until it returns through the return trap
    // (true) or Halt()/an error stops it (false).
    virtual bool Run(uint32_t addr) = 0;
    // Thread-safe: stop every active level.
    virtual void HaltAll() = 0;
    virtual uint64_t Svcs() const = 0;
};

}  // namespace s3e
