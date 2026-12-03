# ARM32 (A32, ARMv5TE / ARMv7) on x86-64: alternatives and prior art

Date: 2026-12-03. Scope: alternatives to Unicorn 2.1.4 for running the Sims 3 guest (armeabi, ARMv5TE, soft-float, ARM mode) on Windows x64, plus static recompilation prior art and Unicorn pitfalls.

Confidence tags: `official` = the project's own source or documentation (or a vendor page); `community` = third-party write-up, benchmark, port or forum post; `inferred` = our reasoning. Source IDs `[S#]` are listed at the end with URLs. Raw copies are in `refs/raw/` (gitignored) where noted.

## Summary

1. **dynarmic is the only mature, embeddable A32 JIT we found that covers our ISA.** Its README lists v3, v4, v4T, v5TE, v6K, v6T2, v7A and v8 as guest versions, the licence is 0BSD, the CI matrix includes `windows-latest`, and the x64 backend has a Windows exception handler for fastmem. `official` [S1][S4][S5][S6]. Gotcha: `UserConfig::arch_version` defaults to `v8`, so v5TE must be set explicitly `official` [S2].
2. **Upstream dynarmic is frozen.** The `lioncash/dynarmic` copy has no code commits after 2024-03-03. The maintained forks are `azahar-emu/dynarmic` (pushed 2026-09-26) and `Vita3K/dynarmic` (pushed 2026-11-23), both 0BSD. `merryhime/dynarmic` and `MerryMage/dynarmic` returned 404 to our `gh` check today `official` [S7][S8][S11].
3. **No published A32 benchmark of dynarmic against Unicorn was found.** The only number is a 2021 forum post where Unicorn beat dynarmic on a microbenchmark. We must measure ourselves `community` [S38].
4. **Unicorn has documented, source-verified behaviours that match our failure mode.** At tag 2.1.4, after every `uc_emu_start` with an `until`, Unicorn invalidates the TB that ends at `until`. TB chaining can make `until` be ignored (open issue 2341). Non-executable trap pages leak TB slots until a flush (open issue 2495). These are not confirmed as the cause of our tb_gen_code crash. `official` [S26][S27][S21][S22].
5. **Closest prior art:** `armbat` (Apache-2.0, dynarmic A32 on Android arm64, README shows The Sims 3 running) `community` [S13]; and the GT Racing Motor Academy PC port (ARMv7 to C to x86 static recompilation with a Unicorn differential harness) `community` [S14].
6. **Not useful for us:** Box86/Box64 (wrong direction: x86 guest on ARM host) [S30]; pound-emu/rem (AArch64 only) [S34]; DeSmuME and melonDS (ARMv5 cores with JITs, but GPL and hardware-coupled) [S31][S32].

Ranked recommendations are at the end.

---

## 1. dynarmic

### 1.1 Repositories, licence, maintenance

| Repo | Licence | Last code activity seen 2026-12-03 | Role |
|---|---|---|---|
| `lioncash/dynarmic` [S7] | 0BSD | last commit 2024-03-03 (author name "Merry"); `fork: false`, no parent | upstream copy used by our reading; README badges still point at MerryMage/dynarmic [S1] |
| `merryhime/dynarmic`, `MerryMage/dynarmic` | n/a | API returns 404 from our machine | original location; not confirmed moved or deleted |
| `azahar-emu/dynarmic` [S8] | 0BSD | pushed 2026-09-26; CMake fixes from 2026-06 | submodule of `azahar-emu/azahar` `official` [S9] |
| `Vita3K/dynarmic` [S11], branch `vita3k` | 0BSD | pushed 2026-11-23; A32/A64 fuzz commits 2026-10/11 | submodule of Vita3K `official` [S12] |
| `third_party/dynarmic` in `dima-xd/armbat` [S13] | 0BSD (per NOTICE) | armbat pushed 2026-12-03 | vendored fork |
| yuzu-mirror, suyu-emu, Borked3DS, NearlyTRex/CitraDynarmic, others | 0BSD | not evaluated | mirrors/forks, found by `gh search repos dynarmic` |

Takedown context `community` [S42]: Nintendo's 2024 settlement with Yuzu's creator is reported as producing a permanent injunction in March 2024. Switch-emulator forks (Eden, Sudachi, Suyu, Citron and others) received DMCA notices in February and August 2026. No takedown of the dynarmic repositories themselves turned up in our searches (absence of evidence, not proof). Azahar, Lime3DS and Citra status in 2025-2026: not found in our searches (see Gaps).

### 1.2 Guest ISA coverage

- Supported guest versions per the README: v3, v4, v4T, v5TE, v6K, v6T2, v7A, 32-bit v8, 64-bit v8. Enum in `arch_version.h`: `v3, v4, v4T, v5TE, v6K, v6T2, v7, v8` `official` [S1][S4].
- Host architectures: x86-64 and AArch64 `official` [S1].
- Default `arch_version` is `v8` `official` [S2]. Our binary is armeabi ARMv5TE, so `v5TE` must be set explicitly.
- Other embeddings use v7: Vita3K `official` [S12]; armbat `community` [S13]. Azahar's CPU page says the 3DS ARM11 is ARMv6K and dynarmic recompiles "the ARMv6K instruction set" `official` [S10].
- `inferred`: v5TE and v6K differ in unaligned-access and some encoding semantics. Our `emu.cpp` chose Cortex-A15 in Unicorn "for unaligned-access semantics" (`src/emu.cpp:66-68`). Verify v5TE behaviour with a differential test, not by assumption.

### 1.3 Embedding API

Source of truth: `src/dynarmic/interface/A32/config.h`, `a32.h`, `arch_version.h` `official` [S2][S3][S4].

- **`UserCallbacks`** (implement these):
  - `CallSVC(uint32 swi)`: pure virtual; called on every SVC.
  - `ExceptionRaised(VAddr pc, Exception)`: pure virtual; covers undefined, unpredictable, hint and breakpoint cases.
  - `InterpreterFallback(VAddr pc, size_t n)`: pure virtual; "must execute exactly num_instructions starting from PC".
  - `AddTicks(u64)` and `GetTicksRemaining()`: pure virtual; cycle budget. Can be disabled via `enable_cycle_counting = false`.
  - Memory: `MemoryRead8/16/32/64`, `MemoryWrite8/16/32/64`, `MemoryWriteExclusive8/16/32/64`, `IsReadOnlyMemory`, `InstructionSynchronizationBarrierRaised` (optional), used when the page table or fastmem has no entry.
- **`UserConfig`** fields that matter for us:
  - `arch_version` (default v8; set v5TE).
  - `page_table`: array of `2^20` byte pointers for 4 KiB pages; `nullptr` entries fall back to callbacks.
  - `fastmem_pointer`: base of a flat arena; accesses become host loads, and faulting accesses are recompiled to use callbacks (`recompile_on_fastmem_failure`, default true).
  - `enable_cycle_counting` (default true).
  - `code_cache_size` (default 128 MiB; the header says up to about 2 GiB on an x64 host).
  - `global_monitor` (exclusives), `coprocessors[16]`, `hook_isb`, `hook_hint_instructions`, `always_little_endian`, `wall_clock_cntpct`.
- **`Jit`**:
  - `Run()` and `Step()`: documented as "Cannot be recursively called".
  - `HaltExecution(HaltReason)`: "Stops execution in Jit::Run". Callable from a callback.
  - `Reset()`: cannot be called from a callback. `ClearCache()` and `InvalidateCacheRange(start, len)` exist.
  - `Regs()`, `ExtRegs()`, `Cpsr()`, `SetCpsr()`.

Nesting (host calls guest, guest calls host, which calls guest again) `official` [S3] + `community` [S9][S13]:
- `Run()` cannot recurse on one `Jit`. armbat creates one `Jit` per nesting level in `AddJit()`, all sharing one arena, and invokes the guest through `Invoke()`, with a return trap address (`SetReturnTrap`) `community` [S13].
- Azahar keeps one `Jit` per page table, in a map keyed by `current_page_table` (`SetPageTable`, `jits.emplace`) `official` [S9].
- `inferred`: for us, a host-to-guest call from an HLE callback becomes a nested `Jit` (or a return to a trap address in the outer loop). Nested runs are not optional features; plan for them.

Reference callback implementations `official`: Azahar `src/core/arm/dynarmic/arm_dynarmic.cpp` implements `CallSVC`, `ExceptionRaised`, `InterpreterFallback` and the exclusive memory writes [S9]. Vita3K `vita3k/cpu/src/dynarmic_cpu.cpp` sets `arch_version = v7`, optional `page_table`, `fastmem_pointer`, `global_monitor`, and `enable_cycle_counting = false` [S12].

### 1.4 Windows / MSVC status

- Upstream CI matrix: `windows-latest`, `ubuntu-latest`, `macos-latest`, with `cpu_detection` 0 and 1 `official` [S5]. The excerpt we read does not show whether the Windows job uses MSVC or clang `inferred`.
- x64 backend has `src/dynarmic/backend/x64/exception_handler_windows.cpp` `official` [S6]. So fastmem is implemented for Windows x64 in the source. We have not tested it `inferred`.
- Real Windows precedent: Clash Royale HLE builds dynarmic (its A64 frontend) on Windows with Visual Studio 2019 or 2022 `community` [S36].
- We have not built any dynarmic fork on MSVC. This is the first gate in the recommendations.

### 1.5 Performance

- No published A32 benchmark comparing dynarmic and Unicorn was found.
- 2021 GBAtemp thread `community` [S38] (secondhand via search summary; fetch returned 403): Unicorn "roughly 18x to 195x slower than native", dynarmic "roughly 52x to 500x slower", release builds from master on 2021-03-01, code in `vdwjeremy/jit-bench` [S37] (`primes` and `fractal` workloads, README only, no result file). Unverified.
- Citra CPU page `official` [S10]: the JIT gives "a modest 15-20FPS boost in most games" and "some games ... a massive 200% speed boost over the interpreter". This compares dynarmic to Citra's own dyncom interpreter, not to Unicorn.
- Unicorn is a block-translating JIT, not an interpreter: "every block ... is translated, executed and cached" `official` [S20]. A claim that Unicorn is an interpreter appears in a third-party DeepWiki page on unidbg `community` [S35]; that claim is wrong.
- `inferred`: dynarmic and Unicorn are both JITs with block caches. The difference is in chaining, invalidation and the ARM-to-host mapping. Measure on our hot functions.

---

## 2. Other ARM32 cores and JITs

| Project | ISA | Licence | Embeddable as CPU library? | Verdict |
|---|---|---|---|---|
| Unicorn 2.1.4 [S19] | QEMU TCG; ARM CPU models (we use Cortex-A15) | GPLv2 `official` | yes (C API) | keep as oracle and fallback. GPL-2 constrains distribution: the MGS Mobile port says its own code is GPLv2 "as required by Unicorn" (`refs/mgsm/README.md`, line 41) |
| QEMU TCG directly | ARM | GPL-2 | no stable library API `inferred` | not recommended; Unicorn is the packaged form of TCG `official` [S19] |
| dynarmic [S1] | v3 to v8 | 0BSD | yes | primary candidate (section 1) |
| Box86 / Box64 [S30] | runs x86 (32/64-bit) guests on ARM hosts | MIT `community` | no | wrong direction; excluded |
| melonDS [S31] | ARMv5 (ARM9) class and ARMv4 (ARM7) class; `ARMJIT_x64` and `ARMJIT_A64` backends | GPL-3.0 | no (DS hardware) | mine it for ARMv5TE semantics only |
| DeSmuME [S32] | ARMv5 (ARM9) with an `armcpu.h` LDT bit; `arm_jit.cpp` behind `HAVE_JIT`, AsmJit | GPL-2.0 | no (DS hardware) | same as melonDS |
| NooDS [S33] | DS | GPL-3.0 | no | not inspected |
| SkyEye / dyncom | ARM interpreter | original not found; `mtaxot/skyeye-1.2.6_rc1` (2017, licence "Other") `community` | yes, but slow | Citra's dyncom "originated in SkyEye" `official` [S10]; interpreter-only, not preferred |
| unidbg [S35] | Java; Unicorn backend (fork `zhkl0228/unicorn`) and dynarmic "fast backend" (README line 20) | Apache-2.0 | Java | DeepWiki says the dynarmic backend is ARM32 only `community`. Good reference for trace and debugger design, not a dependency |
| pound-emu/rem [S34] | AArch64 frontend only | none listed | n/a | Switch emulator's x64-to-ARM64 CPU; excluded |
| libarmvm (GPL-3.0), hxdyxd/arm_emulator (GPL-2.0, ARMv4), JArmEmu (GPL-3.0, ARMv7, educational) | ARM | various | yes | low value; metadata only |
| Clash Royale HLE [S36] | dynarmic A64 | MIT | yes | Windows/MSVC dynarmic precedent, not A32 |

---

## 3. Static recompilation prior art

### 3.1 Projects

| Project | Source ISA | Licence | Status (2026-12-03) | Relevance |
|---|---|---|---|---|
| GT Racing Motor Academy PC port [S14] | ARMv7, ARM and Thumb, VFP and NEON, iOS Mach-O | GPL-3.0 per API; README badge says "MIT OR GPL-3.0" (conflict, noted) | pushed 2026-11-26, v1.0.1 | closest ARM32 static recompiler. Output is 32-bit x86, Windows and Linux |
| N64Recomp [S15] | MIPS | see repo | active | literal per-instruction C; `jalr` becomes a `LOOKUP_FUNC` call; TOML for stubs and patches |
| XenonRecomp [S16] | PowerPC (Xbox 360) | see repo | active | jump tables found by the `mtctr`/`bctr` pattern, emitted as `switch`; functions with jump tables that look like tail calls are not handled |
| remill [S17] | x86, AArch64, SPARC; LLVM bitcode | Apache-2.0 | active | README: "AArch32 (32-bit ARMv8 / ARMv7) support is underway" |
| mcsema [S18] | x86, AArch64 | AGPL-3.0 | archived (API `archived: true`) | README mentions AArch64 only; no ARM32 claim |
| retdec (https://github.com/avast/retdec, API metadata) | multi | MIT | pushed 2026-05-26 | ARM support not checked |

### 3.2 How GT Racing handles the hard parts `official` [S14] (project README, FIXES.md, source files)

- **Function discovery:** from Mach-O `LC_FUNCTION_STARTS`, call targets, and a register tracker for SjLj resume labels. It reports 23,873 functions (14,348 ARM, 9,525 Thumb), with jump tables and literal pools, and "no unresolved indirect jump" (README, "How it works" item 1; `recomp/discover.py`).
- **Flags and registers:** C locals. Branches are `goto`. Jump tables are `switch` (FIXES.md, "Generated code"; `recomp/codegen.py`).
- **Indirect calls and function pointers:** `CALL_IND(t)` calls `rt_call_indirect` (`runtime/arm_rt.h:102,111`). The function checks the import table, then host functions, then a binary search of `rt_dispatch` (sorted by address, bit 0 set for Thumb), trying `a ^ 1` on a miss. A miss is fatal (`host/core/rt_core.c:221-245`, `recomp/codegen.py:180-186`).
- **Interworking:** Thumb versus ARM is carried in bit 0 of the dispatch address. Our image is all-ARM, so this is simpler for us.
- **Exceptions:** SjLj frames. Guest `setjmp`/`longjmp` restore r4-r11, sp, d8 and the frame list (FIXES.md, "ABI and runtime").
- **Testing:** `tests/difftest.py` generates random register, flag and FPSCR states and runs each instruction form in Unicorn (Cortex-A8 model) and in the generated C. It compares regs, NZCV and FPSCR's top nibble. NaN results are equivalent when both sides are NaN (any payload) unless `--strict-nan` is given (`difftest.py` lines 413-450).

`inferred` for us: our image is ARM-only and soft-float, so the Thumb and VFP parts drop out. The dispatch-miss path should route to the Unicorn or dynarmic fallback instead of being fatal. Keep the difftest design, but use our CPU model consistently.

---

## 4. Unicorn pitfalls relevant to us

Each row is checked against our code where possible. "Verified" means read in source at tag 2.1.4.

| # | Pitfall | Evidence | Status | Applies to us? |
|---|---|---|---|---|
| P1 | After every `uc_emu_start` that has an `until`, Unicorn invalidates the TB at `until - 1` (`uc_exit_invalidate_iter` calls `uc_invalidate_tb(exit-1, 1)`), so that block is retranslated on the next run | `qemu/softmmu/cpus.c`, `resume_all_vcpus` (verified at 2.1.4 `official` [S26]) | confirmed in source | yes. `src/emu.cpp:424` calls `uc_emu_start(addr, kReturnTrap, 0, 0)` on every host-to-guest call, so one block is retranslated per call |
| P2 | TB chaining can bypass `until`: a block already chained to the next function's entry falls through (order-dependent) | issue 2341, open, reported on master 7c5db941, Python repro `minimal_tb_chain_repro.py` `official` [S21]; workaround is a TB flush (`UC_CTL_TB_FLUSH`, `include/unicorn/unicorn.h:592`) [S29] | open; not reproduced by us | yes if we chain several guest functions per run |
| P3 | Setting `count` and later calling with `count<=0` deletes the count hook and calls `tb_flush` (drops the whole TB cache) | `uc.c` lines 1194-1199 at 2.1.4 (verified) `official` [S27] | confirmed in source | no, we always pass `count=0`. Do not toggle `count` between calls |
| P4 | Fetch faults on non-executable pages (used as call traps) leave a TB slot behind: about 190 bytes per fault, so about 5M faults fill the 1 GB buffer, then a full flush. On Windows up to 2.1.4 this crashes; fixed on `dev` (issue 2290, closed 2026-02-11, `VirtualAlloc` conflict in `code_gen_buffer_handler`) | issue 2495 (open) `official` [S22]; issue 2290 (closed) `official` [S23] | 2495 open; 2290 fixed on dev | no, our thunks are executable (`src/emu.cpp:82,107`). Would apply if we adopted no-exec traps |
| P5 | Code-buffer placement: the default 1 GB TCG buffer can be mapped far from `libunicorn`, costing about one third more CPU time (macOS arm64, reporter's measurement) | issue 2489 (open) `community` [S24] | open; macOS only | probably yes on Windows (`inferred`). We already expose `S3E_TCG_MB` (`src/emu.cpp:67-70`). Measure sizes |
| P6 | Per-instruction hooks are slow; memory read/write hooks force a PC sync before each event; `UC_HOOK_BLOCK` is cheaper than `UC_HOOK_CODE` | Unicorn FAQ, "Why is my execution so slow?" and PC sync section `official` [S20] | documented | `UC_HOOK_BLOCK` is installed only when the `S3E_PROFILE` env var is set (`src/emu.cpp:89-93`). Our interrupt and invalid-memory hooks are always on, which is expected to be cheap because they fire rarely (`inferred`) |
| P7 | Nested `uc_emu_start` is supported up to `UC_MAX_NESTED_LEVEL = 64`; beyond that it returns `UC_ERR_RESOURCE`; the per-level `until` is stored in `uc->exits[nested_level-1]` | `uc.c:1076-1100,1221` and `include/uc_priv.h:17` at 2.1.4 (verified) `official` [S27][S28] | verified in code; no doc on re-entrance from hooks | yes if HLE calls back into guest. Test it; issue 263 (2015) reported unexpected behaviour with `emu_start` inside basic blocks `community` |
| P8 | The last page of the address space cannot be mapped lazily from the unmapped-memory hook (fails with `UC_ERR_MAP`) | Vita3K's dynarmic test oracle, `tests/unicorn_emu/a32_unicorn.cpp:26-28,53` `official` [S11] | known workaround in Vita3K | only if we map lazily |
| P9 | `UC_TLB_VIRTUAL` is experimental and not benchmarked | Unicorn FAQ `official` [S20] | documented | not used |
| P10 | GPL-2 licence (`README`) | `official` [S19] | — | constrains distribution; see section 5 notes |

Also relevant: issue 862 (closed 2017) `community` [S25]: executing a non-X page that is not in the cache could crash `tb_gen_code`. Old, but the same family as P4.

---

## 5. Prior ports (Marmalade and armeabi games on x86 or ARM)

| Port | Platform and ISA | CPU approach | Licence | Relevance |
|---|---|---|---|---|
| armbat [S13] | Android arm64 phones; armeabi-v7a and armeabi (ARMv6) guests | dynarmic A32 to A64 JIT; flat 4 GiB arena with fastmem; a real bionic from an armeabi-v7a system image; ART for Java; README shows The Sims 3 (self-reported) | Apache-2.0 | the closest analogue for "Sims 3 with a JIT and HLE only where needed". Not Windows |
| GT Racing Motor Academy PC [S14] | iPad ARMv7 Mach-O, to Windows and Linux (32-bit x86) | static recompilation; iOS shims on SDL3 and desktop GL | GPL-3.0 / MIT (conflict noted) | best ARM32 static prior art; Unicorn difftest |
| Clash Royale v1.0.0 HLE [S36] | iOS to Windows and Linux | dynarmic (A64) plus HLE for Mach-O, ObjC, UIKit, GL ES, audio | MIT | MSVC dynarmic precedent |
| Vita3K [S12][S11] | PS Vita ARMv7 | dynarmic (v7, fork) for execution; Unicorn 2.1.4 as the fuzz oracle | GPL-2.0 | shows the dynarmic-vs-Unicorn fuzzing pattern we want |
| MGS Mobile (`refs/mgsm`) | Symbian/N-Gage ARM to Windows, Linux, Android | Unicorn 2.1.4 behind a `Cpu` interface (`mgs_native/cpu.h`), with the comment "a native backend ... or another recompiler can implement the same calls" | GPLv2 (Unicorn) | our own precedent for the abstraction we want |
| RE Degeneration ARM64 (`refs/resident-evil-degeneration-arm64`) | Android ARM32 game | own ARM32/Thumb interpreter in an ARM64 native library; partial coverage (README, stages 117 to 119) | see repo | own-interpreter precedent |
| NFS Shift Android port (`refs/need-for-speed-shift-Android-Port`) | Android ARMv7 (Unity); `port.json` arch `armhf` | runs ARMv7 natively on Linux handhelds with an s3e shim; no translation (README, Portuguese) `community` | see `LICENSE` | native-ARM route; the docs it cites are not in the tree |
| fab-sims3 (`refs/fab-sims3`) | Sims 3 Marmalade, muOS/PortMaster/R36S handhelds | native ARM with its own s3e loader `inferred` from the platform list (README line 6) | see `LICENSE` | our own reference |
| boz-vita, shadowfight2-vita (INDEX) | PS Vita ARMv7 | so_loader-style, native execution | community | native-ARM route |

No Marmalade or armeabi port to x86-64 PC that uses a CPU core other than Unicorn was found `inferred`, after searching the local refs and GitHub.

---

## 6. Soft-float and NaN handling

- **Guest soft-float:** the binary is armeabi (soft-float ABI), so floating-point operations are calls to libgcc `__aeabi_f*` and `__aeabi_d*` helpers `inferred` (from the project's ABI note). If those helpers stay in guest code, every guest CPU (Unicorn, dynarmic, recompiled code) gives bit-exact results by construction. Only HLE or recompiled replacements with host float can break exactness.
- **Default NaN:** ARM with `FPSCR.DN` set produces the default NaN, a quiet NaN with sign 0 (0x7FC00000 single precision). x86 SSE produces the "real indefinite" QNaN with sign 1 (0xFFC00000). `community` [S39] (WebAssembly issue: "x86 uses 1 and ARM uses 0" for NaNs made from non-NaN inputs). GT Racing implements ARM's default NaN explicitly `community` [S14] (FIXES.md, "Floating point"). The exact hex constants are from the summary of an ARM-related search result, not from the ARM ARM: `inferred`. Verify against the ARM ARM before using the constants.
- **Propagation:** both architectures generally return the first NaN operand, but ARM's rule differs when the second operand is a signaling NaN `community` [S39].
- **FTZ and DAZ:** Intel documents these as not IEEE 754 compliant and SSE/AVX-only `official` [S40]. ARM's "RunFast"-style FZ and DN settings are a different mode `community` (Rust issue summary, not a primary source). Do not set host MXCSR FTZ or DAZ for emulated math. `inferred`.
- **ARM and x86 agree for well-defined operations.** Differences are confined to NaN payload and sign, and to special undefined cases `official` [S41] (ARM learning path: "differences only occur in special undefined cases permitted by IEEE 754").
- **dynarmic:** emulates FP in software, with `FPCR.DN` and `FZ` modelled in `common/fp/fpcr.h` `official` [S-dynarmic tree: `src/dynarmic/common/fp/fpcr.h`]. Guest soft-float calls are unaffected.
- **Comparison rule we can reuse:** GT Racing's difftest (section 3.2) treats two NaNs as equal and checks FPSCR's top nibble `community`.
- **Not researched:** Berkeley SoftFloat or similar bit-exact host soft-float libraries, which would be the replacement if we need host-independent helpers. Gap.

---

## 7. Ranked recommendations (for a single-threaded, Windows/MSVC port with a Unicorn fallback and differential testing)

1. **Keep Unicorn as oracle and fallback, and fix the call pattern first** `inferred`. Before any new backend: count host-to-guest calls and TB invalidations per run (P1). Keep `count=0` (P3). Keep thunks executable so no fetch-fault traps are used (P4). Measure `S3E_TCG_MB` sizes on Windows (P5). If we need fetch-trap behaviour later, build Unicorn from `dev` for the Windows crash fix (P4).
2. **Spike dynarmic A32 on MSVC as the primary JIT** `inferred`. Start from `azahar-emu/dynarmic` (most recently maintained; 0BSD) or `lioncash/dynarmic` (frozen since 2024). Configure `arch_version = v5TE`, `enable_cycle_counting = false`, and fastmem or a page table. Our guest memory is already one host-backed arena: `VirtualAlloc(base_ + addr)` mapped with `uc_mem_map_ptr(..., UC_PROT_ALL)` (`src/emu.cpp:97-107`), so the same base could serve as dynarmic's `fastmem_pointer` (`inferred`; we did not check whether `base_` is a fixed reservation at guest addresses). Route `CallSVC` to our HLE dispatcher, `ExceptionRaised` to a Unicorn fallback, and `InterpreterFallback` to a single-instruction Unicorn step over shared memory (this needs register sync; design `inferred`). Gates: (a) it builds with MSVC; (b) it matches Unicorn under a differential test (Vita3K-style fuzzing with single-instruction steps, plus GT-style random register and FPSCR states); (c) a measured speedup on our hot functions, since no published number exists.
3. **If dynarmic is not fast enough, static recompilation of the 2 MB ARM image** `inferred`, following GT Racing's design (section 3.2). Use a dispatch miss to route to the fallback, not a fatal error. The all-ARM, soft-float image removes the Thumb and VFP work.
4. **Adopt GT Racing's difftest design for our own instruction forms** `community` [S14]. Pick one Unicorn CPU model and state it (we use Cortex-A15; Vita3K's oracle uses `UC_CPU_ARM_MAX`; GT uses Cortex-A8). Note the choice in the test.
5. **Soft-float:** keep libgcc `__aeabi_*` as guest code in every backend. If any helper is replaced, canonicalise NaNs to ARM's default, keep host MXCSR at IEEE defaults (no FTZ or DAZ), and check with the difftest. `inferred`.
6. **Do not pursue:** Box86/Box64 (wrong direction), pound-emu/rem (AArch64 only), melonDS and DeSmuME as libraries (GPL and DS-coupled; use them only to check ARMv5TE semantics), mcsema (archived), SkyEye's dyncom (slow interpreter).
7. **Licence:** Unicorn is GPL-2 and GT Racing is GPL-3 (or MIT or GPL-3, per its README). dynarmic is 0BSD, which avoids copyleft for the JIT itself. Check the licence decisions already recorded in `NOTES.md` before choosing. We did not read `NOTES.md` for this KB.

---

## 8. Gaps (not verified, or not searched)

- Primary ARM ARM text for the default-NaN hex constants and `FPSCR.DN`/`FZ` semantics: not reached (ARM learning-path page has no hex values; the summaries came from search snippets).
- A32 benchmark numbers (dynarmic vs Unicorn): none published. The GBAtemp thread returned 403. Own measurements are needed.
- dynarmic MSVC build: not performed; CI compiler unknown from the excerpt. Fastmem on Windows (`exception_handler_windows.cpp`): not tested.
- `lioncash/dynarmic` vs `merryhime/dynarmic`: the original repo returned 404 today. Whether it moved or was deleted is unknown.
- Lime3DS repo: not found under our guessed names. Eden and Citron repos: not checked. "sudachi" search results point to an unrelated NLP project (`WorksApplications/Sudachi`), so the Switch fork's repo was not located.
- SkyEye original: not found via GitHub. NooDS ISA, retdec ARM support, XenonRecomp licence, N64Recomp licence: not checked.
- P2 (issue 2341) reproduction on 2.1.4: not run.
- Searches not done: Chinese, Japanese, Korean and Russian sources on dynarmic or unidbg; papers (QEMU TCG paper is cited by the Unicorn FAQ, not fetched); YouTube transcripts; Reddit and Stack Overflow (not reachable from this environment, per INDEX coverage). Portuguese sources only through the local refs.
- Secondary sources only: WebSearch and WebFetch summaries (GBAtemp, DeepWiki unidbg, WebAssembly issue 619, Intel FTZ/DAZ page, press on takedowns) are cited by URL. Raw copies were not saved.

---

## Sources

Raw copies in `refs/raw/` are named as shown. "Summary only" means no raw copy was kept.

- [S1] https://github.com/lioncash/dynarmic (README: https://github.com/lioncash/dynarmic/blob/HEAD/README.md; raw `refs/raw/dynarmic_README.md.txt`)
- [S2] https://github.com/lioncash/dynarmic/blob/HEAD/src/dynarmic/interface/A32/config.h (raw `refs/raw/dynarmic_A32_config.h.txt`)
- [S3] https://github.com/lioncash/dynarmic/blob/HEAD/src/dynarmic/interface/A32/a32.h (raw `refs/raw/dynarmic_A32_a32.h.txt`)
- [S4] https://github.com/lioncash/dynarmic/blob/HEAD/src/dynarmic/interface/A32/arch_version.h (raw `refs/raw/dynarmic_A32_arch_version.h.txt`)
- [S5] https://github.com/lioncash/dynarmic/blob/HEAD/.github/workflows/x86-64.yml
- [S6] https://github.com/lioncash/dynarmic/blob/HEAD/src/dynarmic/backend/x64/exception_handler_windows.cpp (path from tree; `refs/raw/dynarmic_tree.txt`)
- [S7] https://github.com/lioncash/dynarmic (repo metadata and commit list via `gh api`)
- [S8] https://github.com/azahar-emu/dynarmic (0BSD; pushed 2026-09-26)
- [S9] https://github.com/azahar-emu/azahar (`.gitmodules`; `src/core/arm/dynarmic/arm_dynarmic.cpp`, raw `refs/raw/azahar_arm_dynarmic.cpp.txt`)
- [S10] https://citra.azahar-emu.org/wiki/cpu/ (WebFetch summary)
- [S11] https://github.com/Vita3K/dynarmic (branch `vita3k`; `tests/unicorn_emu/a32_unicorn.cpp`, raw `refs/raw/vita3k_dynarmic_a32_unicorn.cpp.txt`)
- [S12] https://github.com/Vita3K/Vita3K/blob/master/vita3k/cpu/src/dynarmic_cpu.cpp (raw `refs/raw/vita3k_dynarmic_cpu.cpp.txt`)
- [S13] https://github.com/dima-xd/armbat (README raw `refs/raw/armbat_README.md.txt`; `runtime/src/cpu/a32_machine.cpp` raw `refs/raw/armbat_a32_machine.cpp.txt`; `runtime/include/armbat/a32_machine.h` raw `refs/raw/armbat_a32_machine.h.txt`; NOTICE)
- [S14] https://github.com/Adriansyah101/GTRacingMotorAcademy-PC-Port (README, FIXES.md, `recomp/discover.py`, `recomp/codegen.py`, `runtime/arm_rt.h`, `runtime/rt_jump.c`, `host/core/rt_core.c`, `tests/difftest.py`; raw `refs/raw/gtrma_*`)
- [S15] https://github.com/N64Recomp/N64Recomp (raw `refs/raw/n64recomp_README.md.txt`)
- [S16] https://github.com/hedge-dev/XenonRecomp (raw `refs/raw/xenonrecomp_README.md.txt`)
- [S17] https://github.com/lifting-bits/remill (raw `refs/raw/remill_README.md.txt`)
- [S18] https://github.com/lifting-bits/mcsema (raw `refs/raw/mcsema_README.md.txt`)
- [S19] https://github.com/unicorn-engine/unicorn (raw `refs/raw/unicorn_README.md.txt`)
- [S20] https://github.com/unicorn-engine/unicorn/blob/master/docs/FAQ.md (raw `refs/raw/unicorn_FAQ.md.txt`)
- [S21] https://github.com/unicorn-engine/unicorn/issues/2341 (raw `refs/raw/unicorn_issue_2341.txt`)
- [S22] https://github.com/unicorn-engine/unicorn/issues/2495 (raw `refs/raw/unicorn_issue_2495.txt`)
- [S23] https://github.com/unicorn-engine/unicorn/issues/2290 (raw `refs/raw/unicorn_issue_2290.txt`)
- [S24] https://github.com/unicorn-engine/unicorn/issues/2489 (raw `refs/raw/unicorn_issue_2489.txt`)
- [S25] https://github.com/unicorn-engine/unicorn/issues/862 (raw `refs/raw/unicorn_issue_862.txt`)
- [S26] https://github.com/unicorn-engine/unicorn/blob/2.1.4/qemu/softmmu/cpus.c (raw `refs/raw/unicorn_2.1.4_cpus.c.txt`; master copy `refs/raw/unicorn_qemu_softmmu_cpus.c.txt`)
- [S27] https://github.com/unicorn-engine/unicorn/blob/2.1.4/uc.c (raw `refs/raw/unicorn_2.1.4_uc.c.txt`; master `refs/raw/unicorn_uc.c.txt`)
- [S28] https://github.com/unicorn-engine/unicorn/blob/master/include/uc_priv.h (raw `refs/raw/unicorn_uc_priv.h.txt`; same `UC_MAX_NESTED_LEVEL` at 2.1.4)
- [S29] https://github.com/unicorn-engine/unicorn/blob/master/include/unicorn/unicorn.h (raw `refs/raw/unicorn_unicorn.h.txt`)
- [S30] https://github.com/ptitSeb/box86 (WebSearch summary; Box86 README and FOSDEM 2021 page)
- [S31] https://github.com/melonDS-emu/melonDS (`src/ARMJIT.h`, `src/ARM.h`; GPL-3.0)
- [S32] https://github.com/TASEmulators/desmume (`desmume/src/armcpu.h`, raw `refs/raw/desmume_armcpu.h.txt`; `desmume/src/arm_jit.cpp`; GPL-2.0)
- [S33] https://github.com/Hydr8gon/NooDS (GPL-3.0; not inspected)
- [S34] https://github.com/pound-emu/rem (README; raw not kept)
- [S35] https://github.com/zhkl0228/unidbg (README lines 18-20, 349-354); DeepWiki https://deepwiki.com/zhkl0228/unidbg/2.4.4-dynarmic-backend (secondary)
- [S36] https://github.com/Cartyrty/ClashRoyaleHLE (raw `refs/raw/clashroyale_README.md.txt`)
- [S37] https://github.com/vdwjeremy/jit-bench (README; not saved)
- [S38] https://gbatemp.net/threads/how-fast-are-cpu-emulators.584147/ (WebSearch summary; WebFetch returned 403)
- [S39] https://github.com/WebAssembly/design/issues/619 (WebSearch summary)
- [S40] https://www.intel.com/content/www/us/en/docs/dpcpp-cpp-compiler/developer-guide-reference/2025-0/set-the-ftz-and-daz-flags.html (WebSearch summary)
- [S41] https://learn.arm.com/learning-paths/cross-platform/floating-point-behavior/ (WebFetch; no hex values)
- [S42] Takedown press (WebSearch summaries): https://www.tomshardware.com/video-games/nintendo/nintendo-takes-down-over-400-github-repositories-for-switch-emulators-in-one-go-relentless-dmca-strikes-tied-to-piracy-concerns-over-illegal-cryptographic-keys ; https://www.nintendolife.com/news/2026/02/13-switch-emulators-hit-by-latest-wave-of-nintendo-takedowns
- [S-dynarmic tree] `refs/raw/dynarmic_tree.txt` (file list of lioncash/dynarmic at HEAD, 2361 entries)
- Local refs (no URL): `refs/need-for-speed-shift-Android-Port/README.md`, `port.json`; `refs/resident-evil-degeneration-arm64/README.md`; `refs/mgsm/README.md`, `refs/mgsm/mgs_native/cpu.h`; `refs/fab-sims3/README.md`
- Also: https://github.com/unicorn-engine/unicorn/releases (2.1.4, published 2025-09-09 per API)
