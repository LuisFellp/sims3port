# Main loop and callback dispatch (Marmalade / s3e)

Confidence labels as in `INDEX.md`. The official SDK has no prose for these, so the rules below are
community-consistent and are backed by code, not by SDK documentation.

## 1. Canonical loop order

Official sample (Marmalade org, `My2DGame`), in order:
`while(!s3eDeviceCheckQuitRequest())` → fixed-timestep wait with `s3eDeviceYield(1)` until
`s3eTimerGetMs()` advances → `Update()` → `Render()` → `s3ePointerUpdate()` → `s3eKeyboardUpdate()` →
`s3eDeviceYield()`.
Source: https://github.com/marmalade/Made_With_Marmalade_in_minutes/blob/HEAD/My2DGame/src/main.cpp
(official org sample; confidence **official**, Iw2D drawing).

ImGui Marmalade example (IwGx, 2015, now removed upstream; historical mirror, summarised):
`s3eDeviceCheckQuitRequest` → `s3eKeyboardUpdate` → `s3ePointerUpdate` → draw →
`IwGxSetColClear` / `IwGxClear` → `ImGui::Render` → `IwGxSwapBuffers` → `s3eDeviceYield(0)`.
Source: https://skia.googlesource.com/external/github.com/ocornut/imgui/+/cb38caeda402e5b32c67b1c61ffe3e0b123b5651/examples/marmalade_example/main.cpp
(community; the content was read via a summary, so verify the raw text before quoting it).

Habr 161849 (Russian, 2D framework on Marmalade): `s3eKeyboardUpdate` → touchpad `s3ePointerUpdate` →
`desktop.update(s3eTimerGetMs())` → `IwGxClear` → draw → `Iw2DSurfaceShow()` → `s3eDeviceYield(40)`.
Source: https://habr.com/en/articles/161849 (community).

Our game (measured, `--stats` over 20 s; `refs/raw/our-run-stats-20s.txt`): per frame it calls
`s3eDeviceCheckQuitRequest` and `s3ePointerUpdate` once, the three accelerometer getters once,
`s3eTimerGetMs` once, `s3eDeviceYield` about twice, and `eglSwapBuffers` once. It never calls
`s3eSurfaceShow` (presentation is GL via EGL) and never calls `s3eKeyboardUpdate` (in our runs).

## 2. Who pumps events and when callbacks run

| pump point | what it delivers | source / confidence |
|---|---|---|
| `s3eDeviceYield(ms)` | input, timers, socket/sound callbacks, then sleeps | community: fab `refs/fab-sims3/loader/src/s3e_runtime.c:228-240`; boz `s3e_compat.c:7790-7812`; shadowfight2-vita `src/s3e/device.c` (`sf_s3eDeviceYield`, comment "Marmalade delivers every callback (input, timers) on the main thread") |
| `s3eDeviceYieldUntilEvent(ms)` | like yield, but returns early when an event or timer fires; default `0x7fffffff` (forever) | prototype official (dump line 785); behaviour community: boz `s3e_compat.c:7815-7835` |
| `s3eDeviceCheckQuitRequest()` | also pumps input and timers in fab and shadowfight2-vita | fab `s3e_runtime.c:247-251`; shadowfight2-vita `device.c:130` |
| `eglSwapBuffers` / present | input, timers, audio END_SAMPLE in the reference port's swap hook, never reentrant | fab `refs/fab-sims3/loader/src/s3e_gl.c:757-770` (measured: game calls `s3ePointerUpdate` on every frame, 2610 calls in 2940 frames, and consumes touch only through callbacks) |
| `s3ePointerUpdate()` | refreshes polled pointer state (community: boz `s3e_compat.c:8042`) | our `src/hle/input.cpp` pumps SDL in this call; the reference dispatches pointer callbacks from the frame pump, not here |

Callbacks registered with `s3eDeviceRegister`, `s3ePointerRegister`, `s3eKeyboardRegister`,
`s3eSurfaceRegister`, `s3eGLRegister` are invoked by the runtime, never by the registering call. The
community ports dispatch them from the pump points above (boz pumps input in `s3e_vita_pump`, and the
Vita loader comment says Marmalade delivers all callbacks on the main thread). Confidence: **community**.

Our HLE (`src/host.cpp`): `CallbackFire()` has **no callers**. Only `s3eTimerSetTimer` callbacks are
dispatched (inside `HostPump`). So Pointer, Keyboard, Device, Surface and GL callbacks registered by the
game are never invoked (see `docs/kb/blocker-splash.md`, H1).

## 3. Timer semantics

- `s3eTimerSetTimer(ms, fn, user)`: one-shot in the community runtimes and the official SDL backend,
  which re-arms from inside its callback (`marmalade/sdl` `upstream/src/timer/s3e/SDL_timer.c`,
  `timerCallback` calls `s3eTimerSetTimer(id->interval, ...)` again when the callback returns non-zero).
  Also `marmalade/simplemenu` `src/smFeatures.cpp` re-arms (`s3eTimerSetTimer(100, smUpdateFeatures, 0)`).
  Confidence: **official-org code + community**. Re-arming with the same (fn, user) is a no-op in
  boz (`s3e_compat.c:8316-8330`, updates the due time), but fab and our HLE append a second entry.
- Our HLE (`src/host.cpp:95`, `TimerSet`) appends; `HostPump` fires due timers and removes them (one-shot).
- The game never calls `s3eTimerSetTimer` in our 20 s run.

## 4. Device and surface callbacks

- Device callback ids (official dump): PAUSE=0, UNPAUSE=1, EXIT=2, BACKGROUND=22, FOREGROUND=23.
  mgsm's runtime raises PAUSE and UNPAUSE on focus loss and regain (`mgs_native/runtime.cpp` around
  line 1532, which queues the guest callback to run at a safe point). That is one community runtime's
  choice, not an SDK rule. Confidence: **community**.
  EXIT is raised on quit (IwGx trace, `DEVICE: s3eDeviceNotify 2`, `refs/raw/garrulous-moo_iwtrace.txt:430`).
- Surface callback ids (boz header, community): COPYUP=0, SCREENSIZE=1, SCREEN_ROTATE=2.
  IwGx registers SCREENSIZE at startup (`refs/raw/garrulous-moo_iwtrace.txt:287`). The Habr app's
  SCREENSIZE handler only sets a flag, and the size is re-read on the next frame
  (`Desktop::update`, Habr 161849). So a SCREENSIZE callback is a notification, not a required
  startup event. Our game registers SCREENSIZE twice and our HLE never fires it.
- The reference port and shadowfight2-vita make `s3eDeviceRegister` and `s3eSurfaceRegister` no-ops, and
  they still get past the splash in this game family (see blocker doc).

## 5. Open points

- No official prose confirms that Pointer callbacks must fire from `s3eDeviceYield` rather than from
  `s3ePointerUpdate`. The community consensus is the pump point, not the polling call.
- The exact order of device-state callbacks relative to the first frame is unknown.
- Whether `eglSwapBuffers` is a pump point in the SDK's own GL path, or only in the reference port, is
  inferred from fab and not confirmed against an SDK source.
