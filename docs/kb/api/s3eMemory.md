# s3eMemory

Confidence: enum and signatures **community** (boz); behaviour of HEAP/USER-manager **inferred** from our
runs. Our HLE: `src/hle/memory.cpp`.

Sources:
- boz `source/marmalade/s3e_compat.h` 128–137 (`s3eMemoryProperty`), `s3e_compat.c` 6164–6230 (functions): https://github.com/devnoname120/boz-vita/blob/HEAD/source/marmalade/s3e_compat.c (raw `refs/raw/boz-vita_s3e_compat.c.txt`)
- fab reference `src/s3e_runtime.c` heap functions (around lines 1670–1710): https://github.com/fabriciodutra649-bot/The-Sims-3-Android-port (8aa4a53)
- Our run: `refs/raw/our-run-debug-20s.txt` (`s3eMemorySetInt(0, x)` 155,962 calls, values 0, 2, 6, 134217728).
- `docs/s3e-format.md` (ours): user memory manager registration `s3eMemorySetUserMemMgr` alloc/realloc/free in the game (0x4a187ecc/0x4a187f04/0x4a187ee8 per `NOTES.md`).

## Functions

| function | signature | source | our HLE |
|---|---|---|---|
| s3eMemorySetUserMemMgr | `s3eResult s3eMemorySetUserMemMgr(s3eMemoryUsrMgr*)` | boz l.6164 | registers game alloc/realloc/free (ours) |
| s3eMemoryGetInt | `int32 s3eMemoryGetInt(s3eMemoryProperty)` | boz l.6182 | SIZE, FREE, USED, LFB, HEAP (ours) |
| s3eMemorySetInt | `s3eResult s3eMemorySetInt(s3eMemoryProperty, int32)` | boz l.6209 | `S3E_MEMORY_HEAP` sets active heap id; others logged |
| s3eMemoryHeapCreate | `s3eResult s3eMemoryHeapCreate(int32 heapID)` | boz l.6227 | returns 0 (all heaps share one arena) |

## Enums (community, boz)

`s3eMemoryProperty`: `HEAP = 0, SIZE = 1, FREE = 2, USED = 3, LFB = 4, FLAGS = 5, PAGE_SIZE = 6`
(boz `s3e_compat.h` 128–137).
Our HLE: `kReportedHeap` for SIZE and FREE derived from `HeapUsed()`.

## Observed

- The game sets `S3E_MEMORY_HEAP` (key 0) to 0, 2, 6 in a tight loop (~156k calls in 20 s), alongside
  `s3eThread.GetCurrent` and malloc/free churn (~74k/42k). See `blocker-splash.md` section 1.1.
  The meaning of heap ids 2 and 6 is not known.

## Gaps

- Heap id semantics (what 0, 2, 6 select) not known. The reference treats heap index as a pointer into
  `g_heaps` (`s3e_runtime.c` ~1700).
