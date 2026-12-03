# s3ePointer (touch and mouse)

Confidence: callback ids and structs **community** (boz `s3e_compat.h`, checked against the official-org
SDL callback usage in the Habr app); signatures **community** (boz). Our HLE: `src/hle/input.cpp`.

Sources:
- boz `source/marmalade/s3e_compat.h` 330–411 (raw `refs/raw/boz-vita_s3e_compat.h.txt`); `s3e_compat.c` 8007–8270: https://github.com/devnoname120/boz-vita/blob/HEAD/source/marmalade/s3e_compat.h
- Habr 161849 (Russian, Marmalade 2D framework; callback signatures and registration under multi-touch test): https://habr.com/en/articles/161849
- ImGui Marmalade example (historical, summarised): https://skia.googlesource.com/external/github.com/ocornut/imgui/+/cb38caeda402e5b32c67b1c61ffe3e0b123b5651/examples/marmalade_example/main.cpp
- fab reference: game consumes touch only by callback (`refs/fab-sims3/loader/src/s3e_gl.c:757-770`), https://github.com/fabriciodutra649-bot/The-Sims-3-Android-port (8aa4a53)
- Our game: registers Pointer callbacks 0 and 1 (`refs/raw/our-run-debug-20s.txt`, "Pointer callback 0/1 registered").

## Functions

| function | signature | source | our HLE |
|---|---|---|---|
| s3ePointerRegister | `s3eResult s3ePointerRegister(s3ePointerCallback cbid, s3eCallback fn, void* userData)` | boz l.8007 | stores; **never fired** |
| s3ePointerUnRegister | `s3eResult s3ePointerUnRegister(s3ePointerCallback cbid, s3eCallback fn)` | boz l.8032 | removes |
| s3ePointerUpdate | `s3eResult s3ePointerUpdate()` | boz l.8042 | clears pressed/released edges, pumps SDL |
| s3ePointerGetState | `s3ePointerState s3ePointerGetState(s3ePointerButton)` | boz l.8050 | **not implemented** (stub) |
| s3ePointerGetX / GetY | `int32 s3ePointerGetX()` / `GetY()` | boz l.8061 / 8066 | polled position |
| s3ePointerGetInt | `int32 s3ePointerGetInt(s3ePointerProperty)` | boz l.8071 | **not implemented** |
| s3ePointerSetInt | `s3eResult s3ePointerSetInt(s3ePointerProperty, int32)` | boz l.8126 | logs only |
| s3ePointerGetTouchState / X / Y / Pressure | boz l.8228–8270 | **not implemented** |

## Enums and structs (community, boz)

- `s3ePointerCallback`: `BUTTON_EVENT=0`, `MOTION_EVENT=1`, `TOUCH_EVENT=2`, `TOUCH_MOTION_EVENT=3`,
  `WHEEL_CHANGED_EVENT=4`, `CALLBACK_MAX=5` (boz `s3e_compat.h:350-357`).
- `s3ePointerState`: `UP=0, DOWN=1, PRESSED=2, RELEASED=4, UNKNOWN=5` (boz 367–374; our `input.cpp` uses the same bits).
- `s3ePointerButton`: `SELECT=0 (=LEFTMOUSE), RIGHTMOUSE=1, MIDDLEMOUSE=2, MOUSEWHEELUP=3, MOUSEWHEELDOWN=4` (boz 376–385).
- `s3ePointerError`: `NONE=0, PARAM=1, TOO_MANY=2, ALREADY_REG=3, NOT_FOUND=4, UNAVAIL=5`.
- `s3ePointerEvent` (20 bytes; boz l.387–395): `{ uint32 m_Button; uint32 m_Pressed; int32 m_x; int32 m_y; int32 m_Pressure; }`.
  Used as the callback `systemData` for BUTTON and MOTION events.
- `s3ePointerTouchEvent` (boz l.399–411): touch id plus x, y, pressure (see header).
  Used for TOUCH_EVENT and TOUCH_MOTION_EVENT. Habr 161849 registers `HandleMultiTouchButton(s3ePointerTouchEvent*)` for TOUCH_EVENT and `HandleMultiTouchMotion(s3ePointerTouchMotionEvent*)` for TOUCH_MOTION_EVENT when `s3ePointerGetInt(S3E_POINTER_MULTI_TOUCH_AVAILABLE)` is non-zero, and `HandleSingleTouchButton(s3ePointerEvent*)` / `HandleSingleTouchMotion(s3ePointerMotionEvent*)` otherwise.

## When callbacks fire

Community consensus: during the pump (`s3eDeviceYield`, `eglSwapBuffers` in the reference), on the
main thread, never reentrantly inside the registering or polling call. boz `callback_fire(pointer_callbacks, …)`
at `s3e_compat.c:6931-6953`. shadowfight2-vita: "Marmalade delivers every callback (input, timers) on the main thread" (`device.c`).
Our HLE never fires these (see `blocker-splash.md`, H1).

## Observed

- The game calls `s3ePointerUpdate` once per frame and never calls `s3ePointerGetX/Y/State` in our
  20 s run (stats file). The reference measured the same (zero polls, only callbacks). Community.

## Gaps

- No official header for `s3ePointer.h` in our dumps. Values above are community-grade.
- `s3ePointerMotionEvent` type name appears in Habr only; struct layout not checked.
