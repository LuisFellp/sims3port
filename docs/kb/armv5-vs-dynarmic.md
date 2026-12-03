# ARMv5TE semantics vs dynarmic A32 (and melonDS / DeSmuME ARM9, Unicorn/QEMU A15)

Scope: where ARMv5TE (the ARM946E-S / ARM9 core of the DS, the architecture a GCC `armeabi` build targets)
differs from ARMv6+/v7 behaviour, and how dynarmic's A32 frontend implements each case for
`arch_version` = v5TE and v7. Reference points: melonDS and DeSmuME (ARM9 code paths), Unicorn 2.1.4
(QEMU TCG, Cortex-A15 model).

Confidence tags used below:
- **[official]** ARM ARM / TRM text. **Not retrieved in this pass** (no ARM ARM copy was fetched; WebFetch of
  the GBATEK index returned only the first 100 k of 907 k characters and no alignment section). Every ARM ARM
  cell is therefore a gap unless stated otherwise.
- **[source]** read in an emulator or dynarmic source file (file and line given).
- **[test-rom]** from a test ROM source (jsmolka gba-tests, mic ARMwrestler) - these are ARM7TDMI/ARMv4T
  (GBA) or ARM9 (DS) programs; the expectation is the one the ROM checks.
- **[inferred]** our reasoning from the cited code; not verified on hardware or against the ARM ARM.

Local dynarmic tree: `build/deps/dynarmic` (azahar-emu fork). Paths below are relative to
`build/deps/dynarmic/src/dynarmic/`.

Pinned external sources (local copies in `refs/raw/`, gitignored):

| source | pin | local copy |
|---|---|---|
| melonDS | `melonDS-emu/melonDS` @ `8818c4fe2c48790c94bf84d49e91bbd82efe5ebc` | `refs/raw/melonds-src/*.txt` (ARM.cpp, ARM.h, ARMInterpreter*.cpp, ARM_InstrInfo.cpp, ARM_InstrTable.h, CP15.cpp) |
| DeSmuME | `TASEmulators/desmume` @ `b549f71b83287f265b6d74b9e77ef5d98a617190` | `refs/raw/desmume-src/arm_instructions.cpp.txt`, `armcpu.cpp.txt` (`MMU.h` only via `gh search`, not saved) |
| QEMU (Unicorn 2.1.4) | `unicorn-engine/unicorn` tag `2.1.4`, `qemu/target/arm/translate.c` | `refs/raw/unicorn-2.1.4-qemu-arm/translate.c.txt` |
| jsmolka gba-tests | `jsmolka/gba-tests` @ `a7113b67e63f83a9b321696ddd7042ccfad6c881`, `arm/*.asm` | `refs/raw/jsmolka-gba-tests/` |
| mic ARMwrestler (DS) | `mic-/armwrestler` @ `9702182be3d3452a1b07e3ae960070837c593ebf` | `refs/raw/armwrestler-mic/` |

Other sources checked and not useful for ARMv5 text: a Medium post and a Zig issue (secondary; they state that
LDRH with bit 1 of the address set is "unpredictable" before ARMv7 and that ARMv7 added unaligned support;
[community], not authoritative); GBATEK (`problemkaputt.de/gbatek.htm`, 907 k characters, alignment section
not reached).

---

## 0. Key findings (summary)

1. **dynarmic does no ARMv5 alignment work.** There is no rotation of misaligned LDR/SWP, no LDRH/STRH
   masking, no alignment fault. The translator passes the raw address to `ReadMemory*`/`WriteMemory*`
   [source: `frontend/A32/translate/impl/load_store.cpp:91-124` (LDR_imm, `ReadMemory32` at :108),
   `:376-402` (LDRH_imm, raw address), `synchronization.cpp:18-35` (SWP, "TODO: Alignment check")].
   The only misalignment hook is `detect_misaligned_access_via_page_table` (`backend/x64/emit_x64_memory.h:27-60`,
   default 0 in `interface/A32/config.h:~177-180`), which sends straddling accesses to the user callbacks **at the
   raw address**. The rotation/masking must be done by the host callbacks.
2. **`arch_version` changes only two call sites.** `ArchVersion()` is used in `a32_ir_emitter.cpp:94`
   (`ALUWritePC`: ARM-state data-processing writes to PC interwork only for v7+) and `:118`
   (`LoadWritePC`: LDR/LDM to PC interwork for v5+). No translator or decoder code is gated on the version
   (grep of `translate/` and `decoder/` finds none). So v5TE and v7 decode and execute the same instruction set,
   including v6 instructions (REV, SXTB, LDREX, SETEND, CPS, MOVW...).
3. **v6+ instructions are not UNDEFINED on the v5TE configuration** (`decoder/arm.inc:83-94` SXTB..UXTAH,
   `:109-132` SWP/LDREX family, `:310-316` CPS/SETEND/RFE/SRS, all decoded with no version check;
   `translate_arm.cpp:44-48, 95-99`). melonDS treats these as undefined (no table entries, `ARM_InstrTable.h`);
   DeSmuME was not checked for this. Divergence for any code that uses v6 features on a v5TE target.
4. **LDR of a misaligned word:** melonDS and DeSmuME (ARM9) rotate (`ARMInterpreter_LoadStore.cpp:98`,
   `DeSmuME arm_instructions.cpp:3531`). dynarmic and Unicorn (QEMU A-profile, no `MO_ALIGN` on ordinary loads,
   `translate.c:957-969`) do not rotate. The two behaviours diverge for every misaligned LDR, and jsmolka's
   GBA test (ARM7TDMI) checks the rotated behaviour (`single_transfer.asm`, test t355).
5. **LDRH/LDRSH/STRH misaligned:** melonDS (ARM9, `CP15.cpp:855`) and DeSmuME (`MMU.h` READ16/WRITE16 mask
   `& ~1`) use the aligned halfword, no rotation. dynarmic uses the raw address (reads 16 bits starting at the odd
   byte). Unicorn does the same as dynarmic (no `MO_ALIGN`).
6. **SWP misaligned:** melonDS rotates (`ARMInterpreter_LoadStore.cpp:368`); jsmolka (ARM7) rotates
   (`data_swap.asm` t452). dynarmic does not rotate. Unicorn/QEMU uses `MO_UL | MO_ALIGN` (`translate.c:9303`),
   i.e. an alignment check on SWP (divergent from the other three).
7. **Interworking:** dynarmic LDR/LDM/POP to PC interwork (matches ARM9 in melonDS and DeSmuME and QEMU).
   Data-processing writes to PC do **not** interwork on v5 (BranchWritePC masks bits 1:0) but do on v7 (BXWritePC),
   which is the same split melonDS (`ARMInterpreter_ALU.cpp:321`, always ARM) and QEMU use for v7.
8. **MRS/MSR control field:** dynarmic MSR writes only NZCVQ, GE and E; the control field (mode, I, F, T) is
   silently ignored in every mode (`translate/impl/status_register_access.cpp:33-63`). Affects mode switches
   by MSR only.
9. **Unpredictable cases raise an exception, they are not executed:** `arm_LDM` with writeback and base in the
   list raises `UnpredictableInstruction` (`load_store.cpp:797-811`). The project's `Callbacks::ExceptionRaised`
   stops the emulator (`src/cpu_dynarmic.cpp:231-235`), so such a game would stop, not continue.

The project's own comment (`src/cpu_dynarmic.cpp:28-33`) states that dynarmic "has no such option" for ARMv5
alignment semantics and that "v5" is implemented in our callbacks. Finding 1 confirms this.

---

## 1. Misaligned loads and stores

Layout of each row: case | ARMv5TE spec | ARM9 melonDS | ARM9 DeSmuME | dynarmic v5 / v7 | Unicorn A15 | diverges?

| case | ARMv5TE spec | ARM9 melonDS | ARM9 DeSmuME | dynarmic (v5 / v7) | Unicorn A15 (QEMU 2.1.4) | diverges? |
|---|---|---|---|---|---|---|
| LDR word, addr bit1:0 = 01/10/11 (rotation) | gap: ARM ARM not retrieved. Expected by ARMv4/v5 convention: word at aligned address rotated right by 8*(addr&3) [inferred] | rotate: `val = ROR(val, (offset&3)<<3)` at `ARMInterpreter_LoadStore.cpp:98` (A_LDR), `:115` (A_LDR_POST) [source] | rotate: `OP_LDR` macro `arm_instructions.cpp:3530-3531` [source] | raw unaligned read, no rotation: `load_store.cpp:105-108` / `EmitA32ReadMemory32` [source]; v5 and v7 identical | no rotation: `gen_aa32_ld_i32` (`translate.c:957-969`) adds `MO_ALIGN` only for M-profile; A-profile loads are unaligned-tolerant and unrotated [source] | **yes**: ARM9 rotates; dynarmic and Unicorn do not |
| LDR to PC, misaligned (bit0 of the rotated value selects Thumb) | gap; interworking on v5 [inferred] | rotate, then Thumb select: `:98-103` (`val &= ~1` only for Num==1, ARM9 goes via JumpTo, which takes bit0) [source] | rotate, then `T = BIT0(R15)` for PROCNUM 0: `arm_instructions.cpp:3530-3538` [source] | `LoadWritePC` -> `BXWritePC` (interworks) on v5 and v7 [source]; but the value is the raw unrotated one | raw unrotated value, then `gen_bx` semantics [source: `translate.c` load path; interworking not re-read] | **yes**: different PC/T (see V06) |
| LDRH, addr bit0 = 1 | gap [inferred: UNPREDICTABLE before ARMv7 per secondary sources] | aligned halfword, no rotation: `CP15.cpp:855` (`addr &= ~1`, ARMv5::DataRead16) [source] | aligned halfword: `READ16` masks `& 0xFFFFFFFE` (`desmume/src/MMU.h`, seen via `gh search`) and `OP_LDRH_P_IMM_OFF` `arm_instructions.cpp:2535-2540` [source] | raw address: `load_store.cpp:376-402` (`ZeroExtendHalfToWord(ReadMemory16(address))`, no masking) [source]; v5 and v7 identical | raw address, no `MO_ALIGN` (same QEMU path as LDR) [source] | **yes** vs ARM9; ARM7/GBA (jsmolka t408) rotates by 8: a third behaviour |
| LDRSH, addr bit0 = 1 | gap | aligned halfword then sign-extend: `ARMInterpreter_LoadStore.cpp:310-316` (`DataRead16` masks) [source] | `OP_LDRSH_P_IMM_OFF` `arm_instructions.cpp:2752-2755`: `READ16` (masked) then `(s16)` [source] | raw address then sign-extend [source] | raw address [source] | **yes** |
| STRH, addr bit0 = 1 | gap | `DataWrite16` on ARMv4 masks bit0 (`ARM.cpp:1162-1170`); ARMv5 override not read (CP15.cpp, not yet checked) [gap] | `WRITE16` masks `& 0xFFFFFFFE` (`MMU.h`) [source] | raw address `WriteMemory16` [inferred from translator; not re-read] | raw address [inferred] | **yes** vs ARM9 |
| STR word, misaligned | gap | masks bits 1:0 (`DataWrite32`, `ARM.cpp:1171`; ARMv5 override not read) [gap] | `WRITE32` masks `& 0xFFFFFFFC` (`MMU.h`) [source] | raw address [inferred] | raw address [inferred] | **yes** (store is aligned on ARM9, unaligned on dynarmic/Unicorn) |
| LDRD / STRD (v5TE only), address not 8-aligned | gap | `A_LDRD`/`A_STRD` (`ARMInterpreter_LoadStore.cpp:240-275`) run **only on ARM9 (`Num == 0`)**; `DataRead32` masks bits 1:0 per word [source] | `OP_LDRD_STRD_POST_INDEX` `arm_instructions.cpp:6008-6047`: two `READ32`/`WRITE32` (masked) at addr and addr+4; odd Rd does nothing [source] | `arm_LDRD_imm` (`load_store.cpp:265-307`): `ReadMemory64(ATOMIC)` at raw address, no check; LDRD/STRD exist from v5E (`arm.inc:158-175`) [source] | `op_ldrd_ri` (`translate.c:9169-9190`): two `MO_UL` loads, no `MO_ALIGN`, gated only by `ENABLE_ARCH_5TE` and odd Rt (`:9194`) [source] | **yes** for misaligned; aligned case agrees |
| LDRD / STRD, 8-aligned address | gap, but aligned case is defined | agrees | agrees | agrees | agrees | no |
| SWP / SWPB, address bit1:0 != 0 | gap | rotates the loaded word: `ROR(val, 8*(base&3))` at `ARMInterpreter_LoadStore.cpp:368`; store to masked address [source] | `OP_SWP` `arm_instructions.cpp:2506-2518` (body not read) | no rotation: `synchronization.cpp:28` `ReadMemory32(..., SWAP)`, `:30` "TODO: Alignment check" [source] | `op_swp(s,a,MO_UL|MO_ALIGN)` `translate.c:9303`: alignment check, so a misaligned SWP faults [source] | **yes**: three different outcomes (rotate / raw / fault) |

Confidence summary for section 1: rows 1, 3, 4, 7 are [source] for both ARM9 emulators and dynarmic; QEMU
rows are [source] for the load path (`gen_aa32_ld_i32`) and [inferred] for the exact store-address behaviour
(stores go through the same helper). ARM ARM text for every misaligned case is a gap.

Note on jsmolka (ARM7TDMI, GBA, ARMv4T, not ARMv5): `single_transfer.asm` t354 (misaligned STR stores aligned),
t355 (misaligned LDR rotated), `halfword_transfer.asm` t407 (STRH misaligned stores aligned), t408 (LDRH misaligned
= `ROR(halfword, 8)`), t409 (LDRSH misaligned), `data_swap.asm` t452 (SWP misaligned rotated by 8, store aligned).
These are [test-rom] for ARM7; they show that the ARM7 and ARM9 emulators agree on rotation for LDR/SWP but
the GBA LDRH rotation is not what melonDS/DeSmuME do for ARM9 LDRH.

## 2. LDM / STM and the PC

| case | ARMv5TE spec | ARM9 melonDS | ARM9 DeSmuME | dynarmic (v5 / v7) | Unicorn A15 | diverges? |
|---|---|---|---|---|---|---|
| LDM, base in list, no writeback | gap; loaded value is the value of Rn | loads in order, so the register written last wins [source: `ARMInterpreter_LoadStore.cpp:469-520` style; LDM body not re-read] | `OP_LDMIA` and friends (`arm_instructions.cpp:4710-4770`, no writeback) [source for structure] | in-order loads, `LDMHelper` (`load_store.cpp:774-794`) [source] | `do_ldm` loads in order, `loaded_base` stored last (`translate.c:10412-10500`) [source] | agree for the simple case (V09 covers base-in-list without writeback; V10 covers base not in list) |
| LDM with writeback, base in list (V10) | gap (ARM ARM not retrieved; the "UNPREDICTABLE" classification is what dynarmic assumes) | not read | `OP_LDMIA_W` `arm_instructions.cpp:4914-4966`: writeback value is stored when a register **above** Rn is in the list; otherwise the loaded value stays [source] | `arm_LDM` rejects it: `load_store.cpp:797-811` returns `UnpredictableInstruction` (exception, instruction not executed) [source] | `loaded_base` is stored after writeback, so **loaded value wins** (`translate.c:10460-10470`) [source] | **yes**: three outcomes (DeSmuME writes back, QEMU keeps loaded value, dynarmic raises) |
| LDM with writeback, base not in list | predictable | predictable | `OP_LDMIA_W` writes back | `LDMHelper` writes Rn (`load_store.cpp:786-789`) [source] | `op_addr_block_post` [source] | no |
| STM, base in list, base is lowest register | stores the original base (ARM ARM text not retrieved) [inferred] | stores old base for ARM9 (`ARMInterpreter_LoadStore.cpp:496-500`: `Num==0` branch stores `oldbase`) [source] | not read (`OP_STMIA_W` `arm_instructions.cpp:5694`) | stores original value (writeback happens after the loop, `STMHelper` `load_store.cpp:876-891`) [source] | stores `load_reg` of Rn, which is the original base (`op_stm` `translate.c:10343-10410`, writeback in `op_addr_block_post`) [source] | no (agreement) |
| STM, base in list, base not lowest, writeback (V13) | gap; the ARM ARM classes this as UNPREDICTABLE in earlier versions [inferred] | stores **old base** on ARM9 (`Num==0` again) [source] | not read | stores original base [source] | stores original base [source] | agree on ARM9 and QEMU/dynarmic; the ARM7 melonDS branch stores the current address (`ARMInterpreter_LoadStore.cpp:497-499`, comment "checkme") |
| STM / STR with PC as stored register | gap (+8 vs +12 is what must be checked against the ARM ARM; not retrieved) | R15 pipeline value; A_UNK uses R15-8 for the instruction address, so R15 = instr+8 in ARM state [inferred from `ARMInterpreter.cpp:39`, `ARM.cpp:51-60`] | not read | `PC()` = instr+8 in ARM state (`a32_ir_emitter.cpp:38-41`) [source] | `read_pc` = `pc_curr + 8` in ARM state (`translate.c:188-191`) [source] | probably agree (+8); unverified against the ARM ARM |
| LDM / POP with PC (interworking, bit0 set) | interworks on v5 (LoadWritePC; gap for text) | `ARMv5::JumpTo` takes bit0 to select Thumb (`ARM.cpp:294-306`) [source] | `OP_LDMIA_W` sets `T = BIT0(tmp)` for PROCNUM 0 (`arm_instructions.cpp:4930-4942`) [source] | `LoadWritePC` -> `BXWritePC` for v5+ (`a32_ir_emitter.cpp:118-122`) [source] | `do_ldm` -> `gen_bx`-style load to PC [source; path not re-read] | agree |
| STM with user bank (`^`) | gap | `isbanked` logic, switches to user bank for the store (`ARMInterpreter_LoadStore.cpp:487-500` region) [source] | not read | `arm_STM_usr` -> `InterpretThisInstruction()` (`load_store.cpp:953-955`): not emulated natively [source] | `op_stm` with `user`: `get_user_reg` (`translate.c:10360-10380`), uses the user bank [source] | **yes** for dynarmic (exception/callback path) |
| LDM ^ without PC (user bank) | gap | not read | not read | `arm_LDM_usr` -> `InterpretThisInstruction()` (`load_store.cpp:868-870`) [source] | `do_ldm` user path (`translate.c:10420-10440`) [source] | **yes** for dynarmic |

## 3. Branches, BLX, BX, PC writes

| case | ARMv5TE spec | ARM9 melonDS | ARM9 DeSmuME | dynarmic (v5 / v7) | Unicorn A15 | diverges? |
|---|---|---|---|---|---|---|
| BLX (imm) | v5 has it; LR = next instr; H bit adds 2 [inferred] | `A_BLX_IMM` `ARMInterpreter_Branch.cpp:41-47`: `JumpTo(R15 + offset + 1)` [source] | not read | `arm_BLX_imm` `a32_branch.cpp:40-48`: sets T, LR = PC+4 [source] | gap (not re-read) | no (expected) |
| BLX (reg) | v5; Rm bit0 selects Thumb | `A_BLX_REG` `ARMInterpreter_Branch.cpp:54-58` -> `JumpTo(R[Rm])` (bit0 selects Thumb) [source] | `OP_BLX_REG` `arm_instructions.cpp:3099` (body not read) | `arm_BLX_reg` `a32_branch.cpp:51-65`: `BXWritePC` (interworks) on all versions [source] | gap | no (V19) |
| BX | v5; bit0 selects Thumb | `A_BX` `ARMInterpreter_Branch.cpp:49-52` [source] | `OP_BX` `arm_instructions.cpp:3084-3096`: `T = BIT0`, `R15 = tmp & (0xFFFFFFFC \| T<<1)` [source] | `arm_BX` `a32_branch.cpp:68-81`: `BXWritePC`, `A32BXWritePC` sets T from bit0 (`backend/x64/a32_emit_x64.cpp:692-720`) [source] | gap | no |
| ALU write to PC (MOV pc, rX) in ARM state, bit0 = 1, bit1 = 0 (V21) | v5: BranchWritePC, bits 1:0 cleared, stays ARM [inferred from v5 convention; ARM ARM not retrieved] | `JumpTo(res & ~1)`, stays ARM (`ARMInterpreter_ALU.cpp:312-321`) [source] | not read | v5: `BranchWritePC` (`a32_ir_emitter.cpp:101-110`): stays ARM, bits 1:0 masked [source]. v7: `BXWritePC`: **interworks**, T=1 [source, `:92-99`] | v7 interworks (`gen_bx`) [inferred from ALUWritePC usage in QEMU; not re-read] | **yes** v5 vs v7 (dynarmic config changes it) |
| ALU write to PC, bit1 = 1 (V22: r0 = 0x103) | v5: bits 1:0 ignored -> 0x100 ARM [inferred] | `JumpTo(0x102)` ARM, bit1 **not** masked (`ARMInterpreter_ALU.cpp:321` clears only bit0; fetch takes `addr & 2` into account, `ARM.cpp:~320-330`) [source, behaviour inferred] | not read | v5: PC=0x100, ARM. v7: PC=0x102 (`BXWritePC` does `and 0xFFFFFFFE`), T=1 [source] | v7 path [inferred] | **yes** (melonDS differs from both) |
| LDR PC / LDM PC / POP PC interworking on v5 | interworks (ARMv5 LDR/LDM PC rule) [inferred] | yes (ARM9) (`ARMInterpreter_LoadStore.cpp:120-124`, `ARM.cpp:294-306`) | yes (`arm_instructions.cpp:3535-3538`, `4930-4942`) | yes (`a32_ir_emitter.cpp:118-122`) | yes [source] | no (agree) |

Note on ARMv4 (ARM7, for contrast): melonDS clears bit0 on LDR PC for ARM7 (`ARMInterpreter_LoadStore.cpp:103,120`,
`Num==1`), and ALU writes to PC on ARM7 use the same path. dynarmic `LoadWritePC` uses `BranchWritePC` for v4
(`a32_ir_emitter.cpp:118-122`, the `>=5` test), so the v4 setting is the ARM7 one.

## 4. DSP extension (ARMv5TE): saturation, Q flag, multiplies

Encodings are checked in section "Test vectors" against `decoder/arm.inc:233-246`.

| case | ARMv5TE spec | ARM9 melonDS | ARM9 DeSmuME | dynarmic (v5 / v7) | Unicorn A15 | diverges? |
|---|---|---|---|---|---|---|
| QADD / QSUB, Q on saturation, result saturated | gap (text); saturating add/sub sets Q, sticky [inferred] | `A_QADD` `ARMInterpreter_ALU.cpp:1074-1086`: `OverflowAdd` -> clamp, `CPSR |= Q` (ARM9 only; `Num!=0` -> undefined) [source] | `OP_QADD` `arm_instructions.cpp:3209-3230`: Q and clamp [source] | `arm_QADD`/`arm_QSUB` (`saturated.cpp:108-145`): `SignedSaturatedAdd/SubWithFlag`, `OrQFlag` [source] | QADD/QSUB exist in QEMU as `ENABLE_ARCH_5TE` ops [source: gate pattern `translate.c:9025-9060` region; not re-read] | no |
| QDADD / QDSUB (double the second operand, saturating) | gap [inferred: `sat(Rm + sat(2*Rn))`] | not read | `OP_QDADD` `arm_instructions.cpp:3251-3270` [source] | `arm_QDADD`, `arm_QDSUB` (`saturated.cpp:146-189`): Q from either step [source] | gap | no (V25, V26) |
| SMLAxy: Q on accumulate overflow only | gap [inferred: Q set when the 32-bit add overflows, product cannot] | not implemented on ARM7; ARM9 path not re-read (`ARM_InstrInfo.cpp:434-436` makes SMLAxy..SMULxy NOP for Num==1 only) | `OP_SMLA_B_B` `arm_instructions.cpp:3353-3364`: `OverflowFromADD` -> Q [source] | `arm_SMLAxy` `multiply.cpp:241-263`: `OrQFlag(GetOverflowFrom(result))`, no Q from product [source] | gap | no (V27) |
| SMULxy: never sets Q | gap [inferred] | ARM9 decode path in `ARM_InstrInfo.cpp:425-436` (not re-read) | `OP_SMUL_B_B` `arm_instructions.cpp:3316-3322` (no Q) [source] | `arm_SMULxy` `multiply.cpp:265-285`: no Q [source] | gap | no (V29) |
| SMLALxy | gap [inferred: no Q] | not read | not read | `arm_SMLALxy` `multiply.cpp:212-239`: no Q [source] | gap | no |
| SMLAWy: Q on accumulate overflow | gap [inferred] | not read | `OP_SMLAW_B` `arm_instructions.cpp:3494-3510` (not read in detail) | `arm_SMLAWy` `multiply.cpp:287-309`: product = `LSW(LSR(n*m16, 16))`, Q from add overflow [source; the 64-bit logical shift gives the same low 32 bits as ARM shift] | gap | no (V28) |
| SMULWy | gap [inferred: no Q] | not read | `OP_SMULW_B` `arm_instructions.cpp:3468-3478` [source] | `arm_SMULWy` `multiply.cpp:311-331`: no Q [source] | gap | no |
| SMUL/SMLA/SMLAL/SMULL with x,y = top/bottom halves | gap; half selection by x/y [inferred] | halfword selection at `ARMInterpreter_ALU.cpp` (not re-read) | `OP_SMUL_T_B` etc. `arm_instructions.cpp:3325-3351` | `multiply.cpp:225-233` etc.: `ArithmeticShiftRight(n,16)` for top, `SignExtendHalf` for bottom [source] | gap | no |

## 5. CLZ, MUL / MLA / UMULL / SMULL flags, MRS / MSR, SWP

| case | ARMv5TE spec | ARM9 melonDS | ARM9 DeSmuME | dynarmic (v5 / v7) | Unicorn A15 | diverges? |
|---|---|---|---|---|---|---|
| CLZ of 0 | 32 [inferred from the ARMv5 definition: CLZ returns the number of leading zero bits, 32 for zero] | loop over bytes; for zero gives 32 (traced: 4 iterations, then `clz8(0xFF)=0`) [source, `ARMInterpreter_ALU.cpp:1050-1073`] | `OP_CLZ` `arm_instructions.cpp:3173-3180`: `Rm==0 -> 32` [source] | `CountLeadingZeros` -> `EmitCountLeadingZeros32` (`emit_x64_data_processing.cpp:1557-1579`): LZCNT path gives 32 for 0 [source]; non-LZCNT fallback not read [gap]. `arm_CLZ` `misc.cpp:60-72` rejects PC | `clzi 32` (`translate.c:8777-8789`) = 32 for 0 [source] | no (expected) |
| CLZ: v5 instruction (not v6) | exists from v5T [inferred] | `arm.inc`-equivalent: `ARM_InstrTable.h` has CLZ (`A_CLZ` with UnkOnARM7 flag) [source] | `OP_CLZ` [source] | `arm.inc:195` (`v5`), no gating [source] | gated `ENABLE_ARCH_5` (`translate.c:8782`) [source] | no |
| MULS: C flag | gap. C is "unaffected" on v5 or "meaningless" on v4 is the ARM ARM question; not retrieved [gap] | `if (Num==1) SetC(0)` (`ARMInterpreter_ALU.cpp:774`): **ARM9 leaves C unchanged**, ARM7 clears it [source] | `OP_MUL_S` `arm_instructions.cpp:2333-2342`: N and Z only, C untouched [source] | `arm_MUL` `multiply.cpp:49-66`: `SetCpsrNZ` only, C untouched [source] | `op_mla` -> `gen_logic_CC` (`translate.c:8245`): N, Z; C untouched in `gen_logic_CC` [inferred, definition not in the excerpt read] | agree on ARM9 (C unchanged); ARM7 (melonDS) differs |
| MLAS | as MULS [gap] | as MULS [source] | `OP_MLA_S` `arm_instructions.cpp:2344` [source] | `arm_MLA` `multiply.cpp:11-28`: N, Z only [source] | `op_mla` (`translate.c:8240-8250`) [source] | agree |
| UMULL / SMULL with S (N, Z; C and V) | gap; C and V are "unaffected" or "meaningless" on v4/v5, the spec wording was not retrieved [gap] | not read | `OP_SMULL_S` `arm_instructions.cpp:2473-2485`: N and Z only [source] | `arm_UMULL` `multiply.cpp:183-211`, `arm_SMULL` `:99-127`: `SetCpsrNZ` only (per structure; not re-read in full) [source-partial] | gap | probably agree (V31 vector) |
| MRS (CPSR), user mode | readable in all modes [inferred] | `A_MRS` `ARM_InstrInfo.cpp:461`: reads NZCV for flags [source] | `OP_MRS_CPSR` `arm_instructions.cpp:2970-2976` [source] | `arm_MRS` `status_register_access.cpp:19-30`: `GetCpsr()` [source] | gap | no |
| MSR with control field (mode, I, F, T), user mode | in user mode the control field write is ignored; in privileged modes it writes the mode [inferred] | not read | `OP_MSR_CPSR` `arm_instructions.cpp:3017-3050` (not read in detail) | `arm_MSR_imm`/`arm_MSR_reg` (`status_register_access.cpp:33-63`, `:65-~95`): only NZCVQ, GE and E are written; **control field never written** [source] | `msr` handled in QEMU helper (`translate.c:~8600-8700`, not re-read) [gap] | **yes** (V40), for every arch version |
| SWP / SWPB | v2S..v5; deprecated on v6 [inferred] | rotate on misalignment (section 1) | `OP_SWP` [source] | executes on all versions (`arm.inc:109-110`) [source] | `op_swp` with `MO_ALIGN` (`translate.c:9282-9303`) [source] | yes (section 1) |

## 6. Shifts, RRX, immediate carry, ADC / SBC / RSC flags

| case | ARMv5TE spec | ARM9 melonDS | ARM9 DeSmuME | dynarmic (v5 / v7) | Unicorn A15 | diverges? |
|---|---|---|---|---|---|---|
| LSL / LSR / ASR / ROR by a register >= 32 | LSL/LSR by >= 32 gives 0 (ASR gives sign fill); ROR uses amount mod 32, carry from bit 31 [inferred from the standard shifter definitions; ARM ARM not retrieved] | `ROR` helpers; register-shift not re-read | `ROR_REG` `arm_instructions.cpp:211-216` (`shift&0x1F`) and `OP_AND_ROR_REG` etc. [source] | `EmitLogicalShiftLeft32` (`emit_x64_data_processing.cpp:265-300`): `cmp shift, 32` / `cmovnb` zero path [source]; carry path not fully read [gap] | `translate.c:620-660` helpers (`gen_helper_ror_cc` etc.) [source-partial] | no (V36 expectation) |
| LSR / ASR immediate with imm5 = 0 (= 32) | LSR #0 and ASR #0 mean 32 [inferred] | not read | `ASR` in `S_*` macros [source-partial] | `EmitImmShift` `a32_translate_impl.cpp:75-93`: `imm5 ? imm5 : 32` [source] | `translate.c` (`shift==0` special case) [source-partial] | no |
| ROR #0 = RRX | RRX: shift by 1 through carry [inferred] | `S_ROR_IMM` macro (`arm_instructions.cpp:197-209`, `shift == 0` branch not re-read) | `S_ROR_IMM` [source-partial] | `RotateRightExtended` (`a32_translate_impl.cpp:88-90`) [source] | `gen_...` RRX path in `translate.c` (not re-read) [gap] | no (V37) |
| Carry out of immediate rotation (`ArmExpandImm_C`) | if rotate != 0, carry = bit31 of the result; else carry in [inferred] | not read | `OP_AND_S_ROR_IMM` macros (`arm_instructions.cpp:383-391`) [source-partial] | `ArmExpandImm_C` (`a32_translate_impl.h:50-61`) with `imm_carry` in `data_processing.cpp:169,246,...` [source] | `translate.c:8019,8043,8564` (`ror32`) [source-partial] | no |
| ADC / SBC / RSC flag edge cases | ARM ARM flags; ADCS with C=1 and 0xFFFFFFFF+0 gives Z=1, C=1 (V31-style check) [inferred] | `A_ADC` family (not re-read) | `OP_ADC_S*` (not re-read) | `arm_ADC_reg` and friends (`data_processing.cpp`), carry via `AddWithCarry` [source-partial] | `translate.c` `gen_adc_CC` [gap] | likely identical; V38 covers it |
| ADDS overflow flag | V = signed overflow [inferred] | `OverflowAdd` [source] | `OverflowFromADD` [source] | `AddWithCarry` overflow [source-partial] | `gen_add_CC` [inferred] | no (V39) |

## 7. Other v5 vs v6+ divergences

| case | ARMv5TE spec | ARM9 melonDS | ARM9 DeSmuME | dynarmic (v5 / v7) | Unicorn A15 | diverges? |
|---|---|---|---|---|---|---|
| v6 instructions (REV, SXTB, UXTB, LDREX, SEL, SSAT, PKH, ...) on a v5TE core | UNDEFINED (not in v5TE) [inferred: these are v6 encodings] | no table entries (`ARM_InstrTable.h`), so `A_UNK` (undefined) [source] | not read | **decoded and executed** on v5 config (`arm.inc:83-94, 109-132, 195-220`; no gating) [source] | executed (`ENABLE_ARCH_6` gates, `translate.c:9349, 9508, 9644`; A15 has v6) [source] | **yes** for v5 config (V42, V43) |
| SETEND (v6) | UNDEFINED on v5TE [inferred] | cond=0xF space treated as NOP (`ARM_InstrInfo.cpp:428-429`, `(instr>>28)==0xF` -> `ak_Nop`) [source] | not read | **executed** on v5 config: `arm.inc:311`, `arm_SETEND` changes E via LinkBlock (`status_register_access.cpp:111-114`) [source] | `translate.c` `ENABLE_ARCH_6` gate [source-partial] | **yes** (V41) |
| CPS, RFE, SRS (v6) | UNDEFINED in user mode / v5 [inferred] | not table | not read | executed (`arm.inc:310-316`) [source] | QEMU gating for these not checked [gap] | yes (dynarmic) |
| E bit / big-endian data | v5TE: BE-32 legacy only; E bit via SETEND not in v5 [inferred] | not modelled | not read | E flag is implemented in dynarmic (`ir.current_location.EFlag()` in `load_store.cpp:250-262`, LDRD word swap) [source] | `s->be_data` (BE8/BE32 via `gen_aa32_frob64`, `translate.c:1000-1010`) [source] | yes (only if SETEND executed) |
| UNPREDICTABLE encodings, default config | gap | warns and continues (`ARM_InstrInfo.cpp`, `A_UNK` logs) | not read | `UnpredictableInstruction()` -> `Exception::UnpredictableInstruction` callback; instruction not executed unless `define_unpredictable_behaviour` (`a32_exception_generating.cpp:13`, `config.h:213-216`) [source] | `translate.c` `unallocated_encoding` (undefined) [source-partial] | yes (policy) |
| Exception on UNDEFINED / UNPREDICTABLE in our port | n/a | n/a | n/a | `Callbacks::ExceptionRaised` calls `emu->Stop(3)` (`src/cpu_dynarmic.cpp:231-235`) [source, project code] | n/a | n/a |

---

## Test vectors

Format: name | encoding (ARM state, 32-bit word, little-endian in memory) | initial state | expected ARM9
(melonDS and DeSmuME where they agree; otherwise the cited code) | expected dynarmic v5 / v7 | expected
Unicorn A15 | tags.

Encodings were checked two ways: (1) field layout by hand against the ARM encodings used by
`decoder/arm.inc` (see the bit-pattern column); (2) an automated match of each word against the patterns in
`build/deps/dynarmic/src/dynarmic/frontend/A32/decoder/arm.inc` (the decoder's own bit patterns; a script in
`C:/Users/luis1/AppData/Local/Temp/kbcheck/check.py`, not committed). Every encoding below matched its intended
instruction class in that check. Register field placement (Rd, Rn, Rm, Rs, Ra) was checked by hand.

Memory is given as bytes from the base address (address `0x20000000` unless stated). "raw" means the
unaligned read/write at the raw address that dynarmic and QEMU perform.

### A. Misaligned load / store

- **V01 LDR rotate, addr = base+1.** `E5901000` (LDR r1,[r0]). Init r0=0x20000001; mem 11 22 33 44 00 00 00 00.
  ARM9 (melonDS `ARMInterpreter_LoadStore.cpp:98`, DeSmuME `arm_instructions.cpp:3531`): r1=0x11443322.
  dynarmic v5 and v7: r1=0x00443322 (raw). Unicorn A15: r1=0x00443322. [source] for each side; ARM ARM gap. Diverges.
- **V02 LDR rotate, addr = base+3.** `E5901000`. Init r0=0x20000003; same memory.
  ARM9: r1=0x33221144. dynarmic/Unicorn raw: r1=0x00000044. Diverges. [source]
- **V03 LDRH misaligned.** `E1D010B0` (LDRH r1,[r0]). Init r0=0x20000001; mem 34 12 00 00.
  ARM9 (melonDS `CP15.cpp:855`, DeSmuME `MMU.h` READ16): r1=0x00001234.
  dynarmic v5/v7 and Unicorn (raw): r1=0x00000012.
  ARM7/GBA reference (jsmolka halfword_transfer t408, [test-rom]): ROR 8 of the halfword = 0x34000012.
  Three different answers; the ARM9 answer is what the emulators implement, the ARMv5 spec answer is a gap.
- **V04 LDRSH misaligned.** `E1D010F0` (LDRSH r1,[r0]). Init r0=0x20000001; mem 01 80 00 00.
  ARM9: aligned halfword 0x8001 sign-extended: r1=0xFFFF8001 ([source] melonDS `ARMInterpreter_LoadStore.cpp:310-316`, DeSmuME `:2752-2755`).
  dynarmic/Unicorn raw: halfword at +1 = 0x0080 -> r1=0x00000080. [inferred for dynarmic raw path]
- **V05 STRH misaligned.** `E1C100B0` (STRH r0,[r1]). Init r0=0xBEEF, r1=0x20000001; mem zeros.
  ARM9 (DeSmuME `WRITE16` mask): mem EF BE 00 00 (aligned store). jsmolka t407 (ARM7) also aligned ([test-rom]).
  dynarmic/Unicorn raw: mem 00 EF BE 00. [inferred]. Diverges.
- **V06 LDR PC misaligned, interworking.** `E590F000` (LDR pc,[r0]). Init r0=0x20000001; mem 01 01 00 00.
  ARM9: value ROR 8 = 0x01000001: T=1, PC=0x01000000 ([source] `ARMInterpreter_LoadStore.cpp:98-103`, DeSmuME `:3535-3538`).
  dynarmic v5 and v7: raw value 0x00000001: T=1, PC=0x00000000. Unicorn A15: same as dynarmic. Diverges.
- **V07 LDRD, 8-aligned.** `E1C020D0` (LDRD r2,[r0]). Init r0=0x20000008; mem[8..15] 11 11 11 11 22 22 22 22.
  All: r2=0x11111111, r3=0x22222222. Agree. [source]

### B. LDM / STM / PC

- **V09 LDMIA r0, {r0,r1}** (no writeback). `E8900003`. Init r0=0x20000000; mem[0..7] 11 11 11 11 22 22 22 22.
  All: r0=0x11111111, r1=0x22222222. Agree.
- **V10 LDMIA r2!, {r0,r1}** (base not in list). `E8B20003`. Init r2=0x20000000; same mem.
  All: r0=0x11111111, r1=0x22222222, r2=0x20000008. Agree.
- **V11 LDMIA r0!, {r0,r1}** (base in list, writeback). `E8B00003`. Init r0=0x20000000; same mem.
  DeSmuME (`OP_LDMIA_W`, `arm_instructions.cpp:4914-4966`): r0=0x20000008 (writeback value stored because r1 is above r0).
  QEMU (`translate.c:10460-10470`, loaded base stored last): r0=0x11111111.
  dynarmic: exception `UnpredictableInstruction`, instruction not executed (`load_store.cpp:797-811`).
  ARMv5 ARM: gap. Diverges (three outcomes).
- **V12 STMIA r0, {r0,r1}** (no writeback). `E8800003`. Init r0=0x20000000, r1=0x55555555.
  All: mem[0..3]=00 00 00 20 (0x20000000), mem[4..7]=55 55 55 55. Agree.
- **V13 STMIA r0!, {r0,r1}** (base lowest, writeback). `E8A00003`. Same init.
  All: mem[0..3]=0x20000000; r0=0x20000008. Agree ([source] ARM9 `Num==0` branch, dynarmic `STMHelper`, QEMU `op_stm`).
- **V14 STMIA r1!, {r0,r1}** (base not lowest, writeback). `E8A10003`. Init r0=0x66666666, r1=0x20000100.
  ARM9 melonDS (`ARMInterpreter_LoadStore.cpp:496-500`, Num==0 stores oldbase): mem[0x100]=0x66666666, mem[0x104]=0x20000100; r1=0x20000108.
  dynarmic and QEMU: same as melonDS (original base). ARMv5 ARM: gap (may be UNPREDICTABLE). Agree among these; the ARM ARM is the open question.
- **V15 STMDB sp!, {lr}** (push). `E92D4000`. Init sp=0x20001000, lr=0x12345678.
  All: sp=0x20000FFC, mem[0x20000FFC]=0x12345678. Agree.
- **V16 STMIA r0, {pc}.** `E8808000`. Init r0=0x20000000; instruction at 0x00001000.
  Dynarmic/QEMU: stored value = 0x00001008 (PC+8). melonDS ARM9: R15 pipeline value, expected 0x00001008 [inferred]. ARM ARM value (+8 or +12): gap.
- **V17 STR pc,[r0].** `E580F000`. Same init; same expectation as V16.
- **V18 STMIA r0, {sp}^** (user bank, from SVC). `E8C02000`. Init CPSR mode SVC (0x13); user SP=0x11110000, SVC SP=0x22220000; r0=0x20000000.
  ARM ARM: stores user-mode SP 0x11110000 [inferred]. QEMU (`op_stm` user path, `get_user_reg`): 0x11110000 [source].
  melonDS (`isbanked` logic, `ARMInterpreter_LoadStore.cpp:487-500`): 0x11110000 [inferred].
  dynarmic: `arm_STM_usr` -> `InterpretThisInstruction()` (`load_store.cpp:953-955`): not executed natively. Diverges.
- **V19 POP {pc} = LDMIA sp!, {pc}.** `E8BD8000`. Init sp=0x20000000; mem[0]=00 02 00 00 (0x00000200).
  All ARM9 and v5+: T=1, PC=0x00000200, sp=0x20000004. dynarmic v5 and v7: same ([source] `a32_ir_emitter.cpp:118-122`). Agree.

### C. Branches and PC writes

- **V20 BLX r0.** `E12FFF30`. Init r0=0x00000201, PC(instr)=0x00001000.
  All: PC=0x00000200, T=1, LR=0x00001004. Agree.
- **V21 BX r0.** `E12FFF10`. Init r0=0x00000301.
  All: PC=0x00000300, T=1. Agree.
- **V22 MOV pc, r0 (bit0=1, bit1=0) in ARM state.** `E1A0F000`. Init r0=0x00000101, state ARM.
  ARMv5 / ARM9 (melonDS `ARMInterpreter_ALU.cpp:321`, dynarmic v5 `a32_ir_emitter.cpp:101-110`): PC=0x00000100, T=0.
  dynarmic v7: PC=0x00000100, T=1 (`BXWritePC`). Unicorn A15 (v7): T=1, PC=0x100.
  Diverges between v5 and v7 (the dynarmic config matters). [source for code, [inferred] for the spec v5 column]
- **V23 MOV pc, r0 (bit1=1) in ARM state.** `E1A0F000`. Init r0=0x00000103.
  v5 (dynarmic): PC=0x00000100, T=0. v7 (dynarmic): PC=0x00000102, T=1 (`and 0xFFFFFFFE`, `a32_ir_emitter.cpp:112-114`).
  melonDS: `JumpTo(0x102)` with bit0 clear, so PC=0x102 ARM at the fetch level [inferred from `ARM.cpp:~320-330`]. Diverges.

### D. DSP extension (ARMv5TE)

- **V24 QADD r3,r1,r2.** `E1023051`. Init r1=0x7FFFFFFF, r2=0x00000001, Q=0.
  All ARM9 and dynarmic: r3=0x7FFFFFFF, Q=1 (melonDS `ARMInterpreter_ALU.cpp:1074-1086`; DeSmuME `:3209-3230`). Agree.
- **V25 QSUB r3,r1,r2** (r3 = sat(r1 - r2)). `E1223051`. Init r1=0x80000000, r2=0x00000001, Q=0.
  All: r3=0x80000000, Q=1. Agree [inferred for ARM ARM text; code agreement by DeSmuME `OP_QSUB` `arm_instructions.cpp:3230-3250`].
- **V26 QDADD r3,r1,r2** (r3 = sat(r1 + sat(2*r2))). `E1423051`. Init r1=1, r2=0x40000000, Q=0.
  All: r3=0x7FFFFFFF, Q=1 (sat(2*r2) saturates). Agree [inferred].
- **V27 QDSUB r3,r1,r2** (r3 = sat(r1 - sat(2*r2))). `E1623051`. Init r1=0, r2=0x40000000, Q=0.
  All: r3=0x80000001, Q=1 (second step does not saturate). Agree [inferred].
- **V28 SMLABB r0,r1,r2,r3.** `E1003281`. Init r1=0x00007FFF, r2=0x00007FFF, r3=0x7FFFFFFF, Q=0.
  Product 0x3FFF0001 + 0x7FFFFFFF overflows: r0=0xBFFF0000, Q=1. ARM9: DeSmuME `OP_SMLA_B_B` `:3353-3364` (Q on overflow). dynarmic `multiply.cpp:241-263`. Agree [source].
- **V29 SMLAWB r0,r1,r2,r3.** `E1203281`. Init r1=0x00010000, r2=0x00007FFF, r3=0x7FFFFFFF, Q=0.
  product >>16 = 0x7FFF; sum overflows: r0=0x80007FFE, Q=1. Agree on Q (dynarmic `multiply.cpp:287-309`; DeSmuME `OP_SMLAW_B` `:3494-3510`) [inferred for values].
- **V30 SMULBB r0,r1,r2.** `E1600281`. Init r1=0x00008000, r2=0x00008000, Q=1.
  r0=0x40000000, Q stays 1 (SMULxy never changes Q). DeSmuME `OP_SMUL_B_B` `:3316-3322`; dynarmic `multiply.cpp:265-285`. Agree.

### E. CLZ, flags, SWP, MSR

- **V31 CLZ r0,r1 (zero).** `E16F0F11`. Init r1=0. All ARM9 and dynarmic LZCNT path and QEMU: r0=32.
  DeSmuME `arm_instructions.cpp:3173-3180`, melonDS `ARMInterpreter_ALU.cpp:1050-1073`. Agree. (dynarmic non-LZCNT fallback: gap.)
- **V32 CLZ r0,r1 (0x00010000).** `E16F0F11`. Init r1=0x00010000. All: r0=15. Agree [inferred from definition; code agrees].
- **V33 MULS r0,r1,r2 (zero result).** `E0100291`. Init r1=0, r2=0, C=1, V=1, N=0, Z=0.
  ARM9 (melonDS `ARMInterpreter_ALU.cpp:774`, DeSmuME `OP_MUL_S` `:2333-2342`): r0=0, Z=1, N=0, C=1 (unchanged), V=1.
  ARM7 (melonDS, Num==1): C=0. dynarmic: C=1 (`multiply.cpp:49-66`). Unicorn: C=1 [inferred, `gen_logic_CC`].
  Diverges only for ARM7 melonDS, and the ARM ARM C-flag rule is a gap.
- **V34 SMULLS r0,r1,r2,r3** (r1:r0 = r2 * r3, S set). `E0D10392`. Init r2=0xFFFFFFFF, r3=2, C=1, V=1.
  All: r0=0xFFFFFFFE, r1=0xFFFFFFFF, N=1, Z=0, C=1, V=1. ARM9 DeSmuME `OP_SMULL_S` `:2473-2485` (N, Z only). Agree.
- **V35 SWP r0,r1,[r2].** `E1020091`. Init r2=0x20000000, r1=0x11223344, r0 garbage; mem DD CC BB AA.
  All: r0=0xAABBCCDD, mem 44 33 22 11. Agree.
- **V36 SWP misaligned.** `E1020091`. Init r2=0x20000001, r1=0x11223344; mem[0..7] DD CC BB AA 00 00 00 00.
  ARM9 melonDS (`ARMInterpreter_LoadStore.cpp:368`): r0=ROR(0xAABBCCDD, 8)=0xDDAABBCC; store to aligned address: mem 44 33 22 11.
  jsmolka t452 (ARM7): same rotation, aligned store [test-rom].
  dynarmic: raw read at +1 = 0x00AABBCC; raw write at +1: mem DD 44 33 22 11. Diverges.
  Unicorn A15: alignment check (`translate.c:9303`, `MO_UL|MO_ALIGN`): expected data abort (no register change). Diverges.
- **V37 MOVS r0, r1, LSL r2 (by 32).** `E1B00211`. Init r1=0x00000001, r2=32, C=0.
  Expected: r0=0, C=1 (carry = last bit shifted out, bit0), Z=1, N=0 [inferred from shifter definition].
  dynarmic: shift path via `LogicalShiftLeft` with the `cmp 32`/`cmovnb` result (`emit_x64_data_processing.cpp:265-300`); carry path not fully checked: gap.
- **V38 MOVS r0, r1, RRX.** `E1B00061`. Init r1=0x00000002, C=1. Expected: r0=0x80000001, C=0 [inferred from RRX definition]. dynarmic `a32_translate_impl.cpp:88-90`: `RotateRightExtended`.
- **V39 ADCS r0,r1,r2.** `E0B10002`. Init r1=0xFFFFFFFF, r2=0, C=1.
  All: r0=0, C=1, Z=1, N=0, V=0 [inferred from AddWithCarry definition].
- **V40 ADDS r0,r1,r2 (signed overflow).** `E0910002`. Init r1=0x7FFFFFFF, r2=1.
  All: r0=0x80000000, N=1, Z=0, C=0, V=1 [inferred].
- **V41 MSR CPSR_c, r0 (mode change from SVC to User).** `E121F000`. Init mode SVC (0x13), r0=0x00000010.
  ARM ARM (privileged write of control field): mode becomes User (0x10) [inferred]. dynarmic: control field ignored, mode stays SVC (`status_register_access.cpp:33-63`). Diverges. Unicorn: writes control field (`msr` helper; not re-read). ARM9 melonDS/DeSmuME: not read.

### F. v6 instructions on a v5TE configuration

- **V42 SETEND BE.** `F1010200`. Init CPSR E=0.
  v5TE ARM ARM: UNDEFINED [inferred]. melonDS: cond=0xF treated as NOP (`ARM_InstrInfo.cpp:428-429`). dynarmic v5 and v7: executes, sets E=1 via LinkBlock (`status_register_access.cpp:111-114`; `arm.inc:311`). Diverges (dynarmic v5 does not raise UNDEF).
- **V43 REV r0,r1.** `E6BF0F31`. Init r1=0x11223344. v6+: r0=0x44332211. v5TE: UNDEFINED. melonDS: no table entry, A_UNK. dynarmic (both configs): executes, r0=0x44332211 (`arm.inc:213`, no gating). Diverges for v5 config.
- **V44 LDREX r0,[r1].** `E1910F9F`. Init r1=0x20000000, mem word 0xCAFEBABE. v6+: r0=0xCAFEBABE, monitor set. v5TE: UNDEFINED. dynarmic: executes on v5 config (`arm.inc:116`). Diverges. melonDS: A_UNK.

Vectors E-F flagged [inferred] where no ARM ARM text was checked. V01-V05, V09-V15, V19-V24 are [source]-backed for the
ARM9 emulators; their ARM ARM column is still a gap.

---

## Implications for this project

Context: the game is an armeabi binary built by GCC for v5TE that ran on ARMv7 phones (unaligned access enabled
by the OS, so the phone semantics are v7: LDR no rotation, LDRH/LDRSH/STRH unaligned allowed, SWP alignment
per SCTLR). Our emulator runs it on dynarmic (`src/cpu_dynarmic.cpp`, default `arch_ = v7`, env `S3E_DYN_ARCH`)
or Unicorn (Cortex-A15).

1. **Misaligned access.** The phones ran v7 semantics with unaligned access enabled (LDR not rotated;
   LDRH/LDRSH/STRH unaligned allowed). Default dynarmic and Unicorn match that for LDR, LDRH, STR and LDRD (rows
   1-5 above), and the default `S3E_UNALIGNED=off` path therefore matches the phone. `S3E_UNALIGNED=v5` sends
   misaligned LDR/STR/LDRH/... to the callbacks at the raw address (`detect_misaligned_access_via_page_table = 16|32|64`,
   `src/cpu_dynarmic.cpp:109`), so any ARMv5 rotation has to be written in our callbacks. SWP is not covered by
   that detection (see gaps). The two ARM9 emulators disagree about LDRH (melonDS and DeSmuME: aligned, no
   rotation; jsmolka ARM7: rotated), so a "v5" rule set is a choice that needs a real ARM9 reference (ARMwrestler)
   before it is used to change behaviour.
2. **One dynarmic setting changes semantics for v5 code:** ALU writes to PC in ARM state interwork only when
   `arch_version` >= v7 (V22, V23). Returns (`bx lr`, `pop {pc}`) and LDR-to-PC interwork under both settings, so
   this matters only for `mov pc, rX` / ALU-to-PC patterns with bit0 set. Check the disassembly before relying on it.
3. **v6+ instructions are not rejected on the v5 config** (finding 3). A game compiled for v5TE will not emit them
   (GCC `-march=armv5te` does not use REV/SXTB/LDREX unless it is an `armv6` build), so this only matters if the
   binary was built for v6+ (check the `.ARM.attributes` Tag_CPU_arch in the ELF). The project's `S3E_DYN_ARCH=5`
   therefore does not reproduce a true ARM9 trap on v6 code.
4. **Unpredictable LDM with writeback on base** (V11) raises an exception in dynarmic and stops the emulator
   (`src/cpu_dynarmic.cpp:231-235`). The phone and QEMU load the loaded value; DeSmuME writes back. If the game
   hits this, expect a "dynarmic exception" dump rather than silent wrong state. Check with `S3E_...` logging before
   assuming a dynarmic bug.
5. **MRS/MSR control field is ignored** (V41). Matters only if code switches mode or IRQ masks with MSR.
   Confirm with a CPSR trace if that is suspected.
6. **Exceptions on UNDEFINED/UNPREDICTABLE stop the emulator**, so an unexpected instruction is a crash, not a
   silent wrong answer. This makes the v6-on-v5 divergence (no UNDEF) the more dangerous case: it hides a
   difference rather than stopping.
7. **Differential testing**: vectors V01-V44 can drive a harness that runs the same encodings on dynarmic
   (v5/v7) and Unicorn (A15) and compares; the ARM9 column is the reference only where the emulator source is
   cited above, not a hardware measurement.

## Gaps

- **ARM ARM text not retrieved.** No ARM ARM (DDI0100E for ARMv5TE, DDI0406 for ARMv7) was read. All "spec"
  cells marked [inferred] must be checked against it. In particular: LDRH/STRH/LDRSH with bit0 set; LDRD/STRD
  alignment (v5TE); STR PC stored value (+8 or +12); STM with base in list (non-lowest); MUL/MLA/UMULL C and V
  flags; CLZ of zero (given 32 from pseudocode knowledge, not the text).
- **GBATEK not reached.** The alignment section (ARM7 vs ARM9 rules) was not read (WebFetch covered 100 k of
  907 k characters). The Medium/Zig secondary sources say LDRH misaligned is unpredictable before v7.
- **melonDS gaps.** ARMv5 `DataRead32`/`DataWrite32`/`DataWrite16` overrides are in `CP15.cpp` (only
  `DataRead16`/`DataRead32` read, lines 845-890); the writes were not read. melonDS `A_LDM`/`A_STM` (ARM9 LDM
  with base in list) and `A_MSR` were not read in full. `A_SWP` was read at `ARMInterpreter_LoadStore.cpp:361-375`.
- **DeSmuME gaps.** `OP_SWP` (`arm_instructions.cpp:2506`), `OP_STMIA_W` (`:5694`), `OP_MSR_CPSR` (`:3017`),
  `OP_BLX_REG` body (`:3099`), and the `MMU.h` READ/WRITE macros were only partially read (the READ16/WRITE32
  masks come from `gh search` snippets, not a saved file).
- **Unicorn/QEMU gaps.** The MSR control-field helper, LDR/STR SCTLR.A alignment checks in the TLB path
  (`target/arm/tlb_helper.c` not downloaded), the Cortex-A15 feature set in `unicorn_arm.c` (not read), and the
  register-shift carry path in `translate.c:620-660` were not read.
- **dynarmic gaps.** The non-LZCNT CLZ fallback (`emit_x64_data_processing.cpp:1567-1580`), the carry output of
  register shifts (`EmitLogicalShiftLeft32` carry branch), the STRH/STR/SWP masking (none exists by design), and
  the `detect_misaligned` path for SWAP accesses (not checked whether `AccType::SWAP` is covered by the page-table
  detection). No dynarmic test was run; expectations are from source reading.
- **No hardware data.** No test of V01-V44 on a real ARM9 or ARM7, and no run of the vectors against dynarmic
  or Unicorn in this pass.
- **ARMwrestler** (`refs/raw/armwrestler-mic/armwrestler-ds.asm.txt`): the instruction tests are generated tables
  in `labelone` (lines 717+) and `Test6..9`; only the flag/shift/PC-read checks were read (ASR by 33, MOVS
  r4,r15,lsl r3). The LDR/STR misaligned tests were not extracted (README hint: "word-sized loads from unaligned
  addresses ... STR with R15"); it is an ARM9 ROM and would be the best reference for V01/V06/V16 if its expected
  values can be decoded from the generator.
