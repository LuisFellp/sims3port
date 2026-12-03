# s3eTimer

Confidence: prototypes and behaviour **community** (boz-vita, reference port, official-org SDL
backend); no official prose found. Our HLE: `src/hle/device.cpp`, `src/host.cpp` (`TimerSet`, `HostPump`).

Sources:
- boz-vita `source/marmalade/s3e_compat.c` lines 8273–8345 (raw `refs/raw/boz-vita_s3e_compat.c.txt`): https://github.com/devnoname120/boz-vita/blob/HEAD/source/marmalade/s3e_compat.c
- fab reference `refs/fab-sims3/loader/src/s3e_runtime.c` lines 60–100, 125–190: https://github.com/fabriciodutra649-bot/The-Sims-3-Android-port (commit 8aa4a53)
- official-org SDL backend, timer: https://github.com/marmalade/sdl/blob/HEAD/upstream/src/timer/s3e/SDL_timer.c (raw `refs/raw/marmalade_sdl_SDL_timer.c.txt`)
- mgsm `mgs_native/runtime.cpp` lines 1016–1060: https://github.com/LeithSilver/mgsm/blob/HEAD/mgs_native/runtime.cpp

## Functions

| function | signature | source | our HLE |
|---|---|---|---|
| s3eTimerGetMs | `uint64 s3eTimerGetMs()` | boz l.8273 (community) | returns ms since our start (`HostMs`) |
| s3eTimerGetUST | `int64 s3eTimerGetUST()` | boz l.8275 | **not wired** (no HLE binding, falls to stub) |
| s3eTimerGetUTC | `int64 s3eTimerGetUTC()` | boz l.8277 | ms since epoch |
| s3eTimerGetLocaltimeOffset | `int64 s3eTimerGetLocaltimeOffset(int64* when)` | boz l.8299 | local minus UTC in ms |
| s3eTimerGetInt | `int32 s3eTimerGetInt(s3eTimerProperty)` | boz l.8309 | **not wired** (stub) |
| s3eTimerSetTimer | `s3eResult s3eTimerSetTimer(uint32 ms, s3eCallback fn, void* userData)` | boz l.8316 (community), SDL backend | appends a one-shot timer; fired from `HostPump` |
| s3eTimerCancelTimer | `s3eResult s3eTimerCancelTimer(s3eCallback fn, void* userData)` | boz l.8342 | **not wired**: `TimerCancel()` exists in `src/host.cpp` but no `HLE(s3eTimerCancelTimer)` is registered, so the call goes to the stub |

Note: the reference's header-level prototype `s3eTimerSetTimer(uint32 period_ms, void*, void*)`
returns `uint32` (`refs/fab-sims3/loader/src/s3e_runtime.c:168`), and mgsm's runtime returns 0. Those
signatures differ from boz's `s3eResult` return. Not resolved; our HLE returns 0.

## Enums

- `s3eTimerProperty`: `S3E_TIMER_RESOLUTION = 0` (boz `s3e_compat.h:161-163`); boz returns 1 for it.
  mgsm returns 1 for property 0 too (`runtime.cpp` ~1019), with a comment that the game divides by it.

## Semantics

- One-shot. Community evidence: boz `pump_timers` clears `active` before calling the callback
  (`s3e_compat.c:7531-7546`); fab `dispatch_due_timers` unlinks before calling (`s3e_runtime.c:125-150`);
  the official SDL backend re-arms from inside its own callback (`timerCallback` in `SDL_timer.c`).
- Setting the same (fn, user) again: boz updates the existing entry's due time (`s3e_compat.c:8316-8330`);
  fab and our HLE append a second entry. Confidence: community.
- Fired from the pump: boz in `s3e_vita_pump`, fab in `s3eDeviceYield` / `eglSwapBuffers`
  (`s3e_gl.c:770`). Our HLE in `HostPump` (called from `s3eDeviceYield`, `eglSwapBuffers`, `s3ePointerUpdate`).

## Observed

- The game in our 20 s run calls `s3eTimerGetMs` 450 times and never calls `s3eTimerSetTimer`
  (`refs/raw/our-run-stats-20s.txt`).

## Gaps

- No official prose; repeat semantics from re-arm usage only.
- `s3eTimerSetTimer` return type and prototype conflict between community sources.
