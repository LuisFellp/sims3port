# s3eThread extension (hash 0xcc0b4a28)

Confidence: slot semantics **community, measured in the reference port** (fab `s3e_runtime.c`, pinned 8aa4a53, comments say "medido" = measured on device) and in our `ext_thread.cpp` comments. The game runs single-threaded in our port. Our HLE: `src/hle/ext_thread.cpp`.

Sources:
- fab reference `loader/src/s3e_runtime.c` 1984–2300: https://github.com/fabriciodutra649-bot/The-Sims-3-Android-port (8aa4a53). Slot table at lines 2289–2299 (`/* 4 GetCurrent (medido) */`, `/* 9 LockCreate (medido) */`, `/* 12 LockAcquire (medido) */`, `/* 13 LockRelease (medido) */`, `/* 14 CondCreate (medido) */`); slot 14 is "the only unknown slot the module calls" (line 2118).
- OlhaGatito mirror of the same file (same commit 8aa4a53): https://github.com/OlhaGatito/The-Sims-3-Android-port
- Ours: `src/hle/ext_thread.cpp` (cites the same measurements).

## Slots (20 function pointers, 80 bytes)

| slot | name | behaviour in reference | ours |
|---|---|---|---|
| 0–2 | create / join / detach | never called by this build; refused | `SlotUnsupported` returns -1 |
| 3 | (ours: `SlotOk`) | not observed | 0 |
| 4 | GetCurrent | returns 4000 (main thread id) | returns 4000 |
| 5–8 | (not observed) | — | `SlotOk` 0 |
| 9 | LockCreate | returns a handle | handle from `g_next_handle` |
| 10 | (not observed) | — | 0 |
| 11 | LockDestroy | — | erases lock |
| 12 | LockAcquire(lock, timeout) | recursion counter | +1 |
| 13 | LockRelease | recursion counter | -1 (fails if 0) |
| 14 | CondCreate | returns handle | handle |
| 15–19 | (not observed) | — | 0 |

The wrapper at `0x4a188e88` calls slot 3 through `ldr ip,[ip,#0x10]` (ours, `ext_thread.cpp` comment; the
table is at flags+4).

## Observed

- Our 20 s stats: `s3eThread.GetCurrent` 156,260 calls, `LockAcquire` 87, `LockRelease` 87,
  `LockCreate` 9, `CondCreate` 4 (`refs/raw/our-run-stats-20s.txt`).
- The 156k `GetCurrent` calls are in the same non-yielding loop as the `s3eMemorySetInt` churn
  (see `blocker-splash.md` H3). This is the lead for finding the spin's call site.

## Contradictions found (2026-12-03, second pass)

- fab `loader/src/s3e_runtime.c:1998` lists the slots this build actually uses as **3, 4, 6, 8, 9, 11, 12, 13, 14, 16, 17**
  (comment "slots realmente usados por este build"). The table above says slots 5–8 and 15–19 were never
  observed, and our `ext_thread.cpp` returns 0 for slots 3, 5–8, 10 and 15–19 (logging the first call and counting
  later ones). So the
  claim "not observed" for 6, 8, 16 and 17 is **contradicted** by the reference. fab's own table (lines 2289–2302)
  maps 6, 8, 16 and 17 to no-op functions returning 0, which matches our `SlotOk` behaviour.
- fab says slots 0–2 are never called (line 1999), which agrees with our table.
- Priority note: per the coordinator, s3eThread is no longer the blocker focus (game never creates threads;
  the GetCurrent calls are an allocator lock). This section records only the doc contradiction; the thread API
  search (`s3eThreadCreate`, `LockAcquire`, etc.) found usage in other projects (`marmalade/iwhttp`,
  `macieks/uberengine`, `oxygine`) but no official `s3eThread.h` in the results we saw (the `gh search code` runs
  were not exhaustive).

## Gaps

- Slots 0–2, 5–8, 10, 15–19 never observed; their semantics are unknown (but see the contradiction above for 6, 8, 16, 17).
- The game's use of `GetCurrent` in that loop is not yet tied to a source line.
