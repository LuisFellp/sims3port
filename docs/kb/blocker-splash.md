# Blocker: stuck on "The Sims 3" splash — findings

Scope: priority 1 of the KB brief. Written by the KB research agent. Nothing under `src/`, `NOTES.md`
or git was changed. Sources are cited inline; confidence labels follow `INDEX.md`
(official / community / inferred). Raw copies live in `refs/raw/` (gitignored).

## Summary (read this first)

1. **Our HLE never delivers any registered guest callback.** `CallbackFire()` in `src/host.cpp` has
   no callers in `src/` (checked with grep). The game registers Pointer (ids 0 BUTTON, 1 MOTION),
   Keyboard (0 KEY_EVENT), Device (0 PAUSE, 1 UNPAUSE) and Surface (1 SCREENSIZE) callbacks during
   boot, and none of them ever fires. Only `s3eTimerSetTimer` callbacks are dispatched
   (`HostPump` in `src/host.cpp`). A game that only consumes touch through callbacks cannot see a tap.
   The reference port measured exactly this behaviour for the same game family (see section 3).
2. **Device-size queries return 0.** The game queries `s3eSurfaceGetInt(4)` and `(5)` during boot
   (`S3E_SURFACE_DEVICE_WIDTH` / `DEVICE_HEIGHT`). Our `src/hle/egl_gl.cpp` maps the device size to
   keys `0x10`/`0x11`, so keys 4 and 5 fall through to `default` and return 0. The reference port
   measured a white screen in a sibling game when these returned 0 (`glViewport(0,0,0,0)`).
3. **The steady-state loop is a plain frame loop, not a wait.** A 20 s debug run shows one
   `eglSwapBuffers` per frame, two `s3eDeviceYield` calls per frame, and `s3ePointerUpdate`,
   `s3eDeviceCheckQuitRequest` and the accelerometer reads once per frame. The game never calls
   `s3eTimerSetTimer`, `s3eSurfaceShow` or `s3eDeviceYieldUntilEvent`. So nothing in the loop
   waits on a timer or on a present acknowledgement.
4. **Most of the 20 s run is spent in a tight call pattern with few yields.** `s3eThread.GetCurrent`
   (156,260), `s3eMemorySetInt` (155,962), `s3eMallocBase` (74,542) and `s3eFreeBase` (42,288) are
   called about 350 times per frame, while `s3eDeviceYield` runs only 880 times in total. The
   calls are inferred to sit in one loop (not confirmed: no call-site address was logged). File opens stop after `splash_sims.png` (30 opens
   in total, last open is the splash). Whether that is a spin-wait for a condition or just slow
   work is not yet decided (see "Open questions").
5. **OS id conflict.** Our HLE returns 18 for `s3eDeviceGetInt(S3E_DEVICE_OS)`. The official SDK
   header dump has `S3E_OS_ID_ANDROID = 19` (section 2). The game's own loader value (18) was taken
   from `libs3e_android.so`, so this needs a decision. It is not proven to cause the splash stall.

Ranked hypotheses for the stall, with the experiment that tests each one, are at the end.

## 1. What our run actually shows

Our own runs (not the user's), `build/RelWithDebInfo/sims3port.exe`, 20 s each, scratchpad copies:

- `--stats` (raw copy: `refs/raw/our-run-stats-20s.txt`): per-import call counts, listed in section 1.1.
- `--log debug` (raw copy: `refs/raw/our-run-debug-20s.txt`, about 184k lines, almost all
  `s3eMemorySetInt`): device/surface/input registrations, the sequence of `s3eSurfaceGetInt` keys,
  and the last file opened.

### 1.1 Call counts over 20 s (stats)

| import | calls | note |
|---|---|---|
| s3eThread.GetCurrent | 156,260 | inner loop, not yield-bound |
| s3eMemorySetInt | 155,962 | cycles heap id 0/2/6 (`[D][mem] s3eMemorySetInt(0, x)`) |
| s3eMallocBase / s3eFreeBase | 74,542 / 42,288 | allocation churn in the same loop |
| glUniformMatrix4fv, glVertexAttribPointer, glDrawArrays, glDrawElements | 29,905 / 28,898 / 13,104 / 1,785 | rendering |
| s3eFileRead / s3eFileGetChar | 24,899 / 23,166 | asset reading |
| s3eDeviceYield | 880 | about 2 per frame |
| s3eTimerGetMs | 450 | about 1 per frame |
| eglSwapBuffers | 443 | one per frame |
| s3ePointerUpdate, s3eDeviceCheckQuitRequest, s3eAccelerometerGet{X,Y,Z} | 336 each | once per frame |
| s3eSurfaceGetInt | 19 | keys 0x3, 0x4, 0x5, 0xb (see 1.2) |
| s3eDebugAssertShow | 2 | see 1.3 |
| s3eSurfacePtr | 3 | |
| s3eDeviceRegister | 2 | Device callbacks 0 and 1 |
| s3eSurfaceRegister | 2 | Surface callback 1 (SCREENSIZE), twice |
| s3ePointerRegister | 2 | Pointer callbacks 0 and 1 |
| s3eKeyboardRegister | 1 | Keyboard callback 0 |
| s3eTimerSetTimer | 0 | never called |
| s3eSurfaceShow | 0 | never called |
| s3eDeviceYieldUntilEvent | 0 | never called |

Source: our run output, raw copy `refs/raw/our-run-stats-20s.txt` (generated from `--stats`).

### 1.2 Surface queries during boot (debug log)

Logged in order: `s3eSurfaceGetInt(0x4) -> 0`, `(0x5) -> 0`, then after `Surface callback 1
registered`: `(0xb) -> 0`, `(0x3) -> 0`, `(0x3) -> 0`, `(0xb) -> 0`. Source:
`refs/raw/our-run-debug-20s.txt` (lines 43–44 and 86–89). Our HLE: `src/hle/egl_gl.cpp`,
`HLE(s3eSurfaceGetInt)`, cases `0x00/0x10` width and `0x01/0x11` height; keys 3, 4, 5, 11 hit the
default branch and return 0.

### 1.3 Assert and extension messages (info log)

```
[W][game] ASSERT (2): error loading extension: s3eAndroidJNI
[W][game] ASSERT (2): error loading extension: s3eVFS
```

Our `s3eExtGetHash` returns `S3E_RESULT_ERROR` for both (`src/hle/debug_ext.cpp`), and
`s3eDebugAssertShow` returns 2. Official enum `s3eErrorShowResult`: CONTINUE=0, STOP=1, IGNORE=2,
AGAIN=3 (official header dump, section 2). So 2 = IGNORE is a benign "continue" answer; it is not
the likely loop trigger.

### 1.4 Files

Opens in order (info log): `HighRes/images/splash_ea.png`, `dlc.dz` (not found), `HighRes\res.dz`
(mounted, 679 members), `/sim3set` (read, then written), `HighRes/images/splash_sims.png`. No
`licenseserver/*` file is opened, so the licence path does not start in this run. The APK ships
`licenseserver/*.txt` (13 locales, under 300 bytes each).

## 2. Official / SDK header facts

Source of record: a preprocessed SDK header dump committed to the public `marmalade` GitHub org,
`marmalade/s3eGooglePlayGames`, file `build_s3egoogleplaygames_android_linux_scons_arm/s3eGooglePlayGames_register.ii`.
It includes `c:/dev/ahorvath_barium/depot/sdk/main/s3e/h/s3eDevice.h`, `s3eDebug.h`, `s3eTypes.h`.
Raw copy: `refs/raw/marmalade-SDK-s3eGooglePlayGames_register.ii.txt`. Confidence: **official**
(SDK header text), but the SDK version of this dump is not stated; the game runtime reports
`8.6.1 [20170301135425]` (`strings apk/lib/armeabi/libs3e_android.so`). Comments are stripped by
the preprocessor, so behaviour text below comes from community sources and is labelled as such.

### 2.1 Device

- `typedef enum s3eDeviceCallback`: `S3E_DEVICE_PAUSE = 0`, `S3E_DEVICE_UNPAUSE = 1`,
  `S3E_DEVICE_EXIT = 2`, `S3E_DEVICE_VOL_UP = 17`, `S3E_DEVICE_VOL_DOWN = 18`,
  `S3E_DEVICE_MAINS_POWER_CHANGED = 20`, `S3E_DEVICE_BACKGROUND = 22`, `S3E_DEVICE_FOREGROUND = 23`,
  `S3E_DEVICE_NETWORK_ONLINE = 24`, `S3E_DEVICE_NETWORK_OFFLINE = 25`, `S3E_DEVICE_SIMULATOR_RESTART = 26`,
  `S3E_DEVICE_APPLICATION_ACTIVE = 27`, `..._INACTIVE = 28`, `..._FULLSCREEN = 29`,
  `..._THUMBNAIL = 30`, `..._INVISIBLE = 31`. Source: official dump, lines 766+.
  The same numbers are in boz-vita `source/marmalade/s3e_compat.h` (community, consistent).
- Prototypes (official dump, lines 731–842, 1187–1236):
  - `int64 s3eDeviceYield(int32 ms = 0)`
  - `void s3eDeviceUnYield()`
  - `void s3eDeviceYieldUntilEvent(int32 ms = 0x7fffffff)`
  - `s3eResult s3eDeviceRegister(s3eDeviceCallback cbid, s3eCallback fn, void* userdata)`
  - `s3eResult s3eDeviceUnRegister(s3eDeviceCallback cbid, s3eCallback fn)`
  - `void s3eDeviceRequestQuit()`, `s3eBool s3eDeviceCheckQuitRequest()`, `s3eBool s3eDeviceCheckPauseRequest()`
  - `void s3eDeviceExit(int code = 0) __attribute__((noreturn))`
  Note: our `HLE(s3eDeviceYield)` returns 0 (official returns int64; boz returns `now_ms()`), and
  `s3eDeviceYieldUntilEvent` defaults to 0x7fffffff, while our HLE caps the wait to 100 ms when
  `ms < 0` (`src/hle/device.cpp`). The game never calls it in our runs.
- `s3eResult`: `S3E_RESULT_SUCCESS = 0`, `S3E_RESULT_ERROR = 1` (official dump).
- Device property keys (official dump, `s3eDeviceProperty`): `S3E_DEVICE_OS=0`, `CLASS=1`, `ID=2`,
  `LANGUAGE=4`, `STATE=5`, `ARCHITECTURE=8`, `OS_VERSION=13`, `SDK_VERSION=19`, `LOCALE=20`,
  `NAME=21`, `TIMEZONE=31`, `PROCESS_ID=33`, `SUPPORTS_SUSPEND_RESUME=34`. Full list in
  `refs/raw/marmalade-SDK-s3eDeviceProperty.txt`.
- **Conflict, OS id:** official `S3E_OS_ID_ANDROID = 19`; boz-vita `S3E_OS_ID_ANDROID 18`;
  our `DeviceInt(0)` returns 18 (`src/hle/device.cpp`, comment "S3E_OS_ID_ANDROID"). Our 18 was
  taken from the game's own loader (`libs3e_android.so`). Action: verify in the .so what the
  game compares against before changing it. Also our key 0x14 is documented as "OS version" while
  the official table has `LOCALE = 20`, and our key 0x24/0x25 (language/country strings) do not
  exist in this dump, which only ends at 34. This is the version mismatch noted above.

### 2.2 Debug

- `s3eDebugCallback`: `S3E_DEBUG_ASSERT = 0`, `S3E_DEBUG_ERROR = 1`.
- `s3eErrorShowResult`: `S3E_ERROR_SHOW_CONTINUE = 0`, `STOP = 1`, `IGNORE = 2`, `AGAIN = 3`.
- `s3eDebugAssertShow(s3eMessageType type, const char* string)` returns `s3eErrorShowResult`.
- `s3eDebugError` codes: `NONE=0 PARAM=1 TOO_MANY=2 ALREADY_REG=3 NOT_FOUND=4`.
(official dump, lines 136–240)

### 2.3 Surface, timers, pointer, keyboard

Not in the dump (the dump only includes Device, Debug and Types). Values below come from
community headers that were checked against the official ones where possible:

- `s3eSurfaceProperty` (boz-vita `s3e_compat.h`, community): `S3E_SURFACE_WIDTH=0`, `HEIGHT=1`,
  `PITCH=2`, `PIXEL_TYPE=3`, **`DEVICE_WIDTH=4`**, **`DEVICE_HEIGHT=5`**, `DEVICE_PIXEL_TYPE=6`,
  `DEVICE_PITCH=7`, `BLIT_DIRECTION=8`, `DISPLAY=9`, `NUM_DISPLAYS=10`, `DEVICE_BLIT_DIRECTION=11`,
  `DEVICE_WIDTH_QUANTISED=12`, `DEVICE_HEIGHT_QUANTISED=13`, `DEVICE_ORIENTATION_LOCK=14`,
  `GL_MODE=15`, `WIDTH_UNSCALED=16`, `HEIGHT_UNSCALED=17`, `UI_SCALE=18`.
  The same ordering appears in `Marmalade_SDL2/Marmalade2SDL/include/s3e.h` (community reimplementation,
  `refs/Marmalade_SDL2`), and in `devnoname120/boz-vita` and `timskillman/Marmalade_SDL2`.
  Our HLE uses 0x10/0x11 for the device size: **this is wrong** (see section 4, H2).
- `s3eSurfacePixelType`: `RGB565 = 0x422`, `RGB888 = 0x445`, `XRGB888 = 0x447` (boz, community).
  Our HLE returns 0 for key 3. The reference port returns 4 for key 3 (`refs/fab-sims3/loader/src/s3e_runtime.c`
  around line 1732) — these disagree, flagged in INDEX.md.
- `s3eSurfaceCallback`: `S3E_SURFACE_COPYUP = 0`, `S3E_SURFACE_SCREENSIZE = 1`,
  `S3E_SURFACE_SCREEN_ROTATE = 2` (boz, community). `S3E_SURFACE_RESIZE_PENDING` is `(s3eSurfaceCallback)2`
  in `marmalade/Web-Marmalade` (`wmClipboard/wmApplication.cpp`, official org, community-grade).
- `s3eSurfaceBlitDirection`: `NORMAL=0`, `ROT90=1`, `ROT180=2`, `ROT270=3`, `NATIVE=4` (boz).
- `s3ePointerCallback`: `BUTTON_EVENT=0`, `MOTION_EVENT=1`, `TOUCH_EVENT=2`, `TOUCH_MOTION_EVENT=3`,
  `WHEEL_CHANGED_EVENT=4` (boz, community).
- `s3eKeyboardCallback`: `KEY_EVENT=0`, `CHAR_EVENT=1` (boz, community).
- `s3eTimerSetTimer(uint32 ms, s3eCallback fn, void* userData)`: one-shot in both community
  runtimes (boz `pump_timers` clears `active` before calling; fab `dispatch_due_timers` unlinks
  before calling). Setting the same (fn, user) again re-arms it in boz (`s3eTimerSetTimer` lines
  8316+).

The IwGx trace from the Marmalade simulator (`jjhartmann/garrulous-moo`, `build_stage1_vc14/iwtrace.txt`,
raw `refs/raw/garrulous-moo_iwtrace.txt`) shows the startup order in a real Marmalade 8.x
runtime: `LOADER: Calling s3eDeviceInit(...)`, then
`GX_VERBOSE: Registering for S3E_SURFACE_SCREENSIZE callback` (line 287), then
`SURFACE: s3eSurfaceSetup: PixelType=RGB565 ... blit=4` (line 288), and at quit
`DEVICE: s3eDeviceNotify 2` (line 430, which is `S3E_DEVICE_EXIT`). Confidence: **community**
(an real log, but from the Windows simulator, not Android).

## 3. What the reference ports do (measured on this game family)

All under `refs/` (see INDEX.md for upstream URLs):

- `refs/fab-sims3/loader/src/s3e_gl.c:757-770` (`host_eglSwapBuffers`): "The Sims 3 (NextOS): o
  jogo chama s3ePointerUpdate TODO quadro (medido: 2610 chamadas em 2940 quadros) e consome o toque
  SO por callback (zero polls de GetState/GetX/GetY)." That is: the game consumes touch **only**
  through callbacks, and the reference dispatches them from the frame pump inside eglSwapBuffers,
  never re-entrantly inside the call that triggered them.
- Same function: timers (`dispatch_due_timers`) and audio END_SAMPLE callbacks are also pumped there.
- `refs/fab-sims3/loader/src/s3e_runtime.c:1741-1755`: keys 4 and 5 return the surface width and
  height, with the note that NFS Shift built `glViewport(0,0,0,0)` from keys 4/5 and rendered
  a white screen when they returned 0.
- `refs/fab-sims3/loader/src/s3e_runtime.c:1749-1760`: key 11 handling, and the rule "every
  unknown key is logged once" (their own lesson).
- `refs/fab-sims3/loader/src/s3e_runtime.c:228-258`: `s3eDeviceYield(ms)` pumps input, dispatches due
  timers, and sleeps 1 ms for `YIELD_NO_CALLBACKS` (INT32_MIN); `s3eDeviceCheckQuitRequest` pumps input.
- `refs/fab-sims3/loader/src/s3e_runtime.c:2414-2420`: `s3eDeviceRegister` is a **no-op** in the
  reference (it does not store the callback). So the reference does not fire device callbacks at all,
  and it still reports the splash path as working. The reference therefore shows that Device
  PAUSE/UNPAUSE are not needed to leave the splash. Surface SCREENSIZE is also a no-op there
  (`s3e_runtime.c:1717-1724`).

Note on `refs/fab-sims3` provenance: this is the mirror `fabriciodutra649-bot/The-Sims-3-Android-port`
at 8aa4a53 (`refs/` remote). The same code is in `OlhaGatito/The-Sims-3-Android-port` (also 8aa4a53).

Other community runtimes:

- `LeithSilver/mgsm` (`mgs_native/runtime.cpp`, GPL-2.0+): pauses on focus loss by firing
  PAUSE (device id 0) and UNPAUSE (id 1) through a queue run at a safe point, not inside the call
  that asked; registers SCREENSIZE only for id 1 (`if (r0 == 1) surface_cbs_.push_back`); and its
  `s3eDeviceYield` sleeps at most 1 ms.
- `devnoname120/boz-vita` (`source/marmalade/s3e_compat.c`, GPL-3.0 per its README): a Vita runtime
  that loads a Marmalade XE3U/softfp image and drives the same kind of game loop. It pumps input,
  timers, socket and sound callbacks in `s3e_vita_pump` (`s3e_compat.c` around line 7790), so a
  yield dispatches **all** registered callback kinds. boz fires the surface COPYUP callback
  inside `surface_present_display`, and it never fires SCREENSIZE, PAUSE or UNPAUSE.
  `s3eDeviceYieldUntilEvent` in boz returns after one pump that produced an event, or at the deadline,
  and is forever only for `0` or `INT32_MAX`. Its README describes it as an XE3U Marmalade runtime
  for a different game (Call of Duty: Black Ops Zombies) on PS Vita; that is a claim in the README,
  not something verified here, and whether it runs the Sims 3 splash is unknown.
- `marmalade/sdl` (official org, `upstream/src/video/s3e/SDL_s3evideo.c`): the official SDL video backend
  calls `s3eSurfaceSetup(S3E_SURFACE_PIXEL_TYPE_RGB565, 0, NULL, S3E_SURFACE_BLIT_DIR_NATIVE)`, reads
  `S3E_SURFACE_DEVICE_BLIT_DIRECTION` and `S3E_SURFACE_WIDTH/HEIGHT`, and presents with
  `s3eSurfaceShow()` (line 417). Community-grade for behaviour, official source.
- `marmalade/Made_With_Marmalade_in_minutes/My2DGame/src/main.cpp` (official sample) main loop, in order:
  `while(!s3eDeviceCheckQuitRequest())` → fixed-timestep wait `s3eDeviceYield(1)` until the timer
  advances → `pGame->Update()` → `pGame->Render()` → `s3ePointerUpdate()` → `s3eKeyboardUpdate()` →
  `s3eDeviceYield()`. Confidence: **official** sample code (Marmalade org), but it uses Iw2D, not GL.
  The loop shows that polling input after render and yielding with 0 at the end is the intended
  shape, and that the timer is read with `s3eTimerGetMs()` once per frame, like our game.

## 4. Hypotheses, ranked

**H1 — input callbacks are never delivered (high; bug).** The game registers Pointer id 0 (BUTTON)
and id 1 (MOTION) and consumes touch only through callbacks (reference, measured). Our
`HLE(s3ePointerUpdate)` only updates the polled state and never calls `CallbackFire("Pointer", ...)`.
If the splash waits for a tap to continue, it waits forever. We did not confirm that the splash
waits for a tap (no string or code read for it yet), so the confidence that this is the stall is
**inferred**.
- Test: in `HostPump`, when an SDL mouse button event arrives, fire the registered Pointer BUTTON
  callback with the event struct layout from boz `s3e_compat.h` (`s3ePointerEvent`), dispatched from
  the frame pump (`eglSwapBuffers` or `s3eDeviceYield`), never inside `s3ePointerUpdate`. Click the window
  during the splash and see whether the game leaves it.

**H2 — device size keys are wrong (high; bug).** The game asks for keys 4 and 5 during boot and gets
0. Our HLE maps the device size to 0x10/0x11 and sends keys 3, 4, 5, 11 to the default branch. The
official/boz numbering puts `DEVICE_WIDTH` at 4 and `DEVICE_HEIGHT` at 5. A zero device size gives
zero-size viewports and layouts. The reference measured this failure mode in NFS Shift.
- Fix to test: return width/height for keys 0,4,12 (width) and 1,5,13 (height); return the pixel type
  for key 3; blit direction NORMAL for key 8/11 (confirm the meaning of key 8 first). Keep unknown
  keys logged once. Confidence the bug is real: **official + community** (boz header, fab measured).
  Confidence it stalls the splash: **inferred**.

**H3 — the stall is a spin-wait on a condition we do not satisfy (medium; needs RE).** The 20 s run
shows `s3eThread.GetCurrent` and `s3eMemorySetInt` at about 156k calls each, plus allocation churn,
and only 880 `s3eDeviceYield` calls. If those calls sit in a loop that never reaches a yield, the
loop can starve input and timers. The call site (lr) is not identified yet, so this is inferred.
- Next step: log the `lr` of the first `s3eThread.GetCurrent` calls after the last file open, then
  disassemble around that address in the XE3U image (`build/sims3_image.bin`, base 0x4A000000) with
  `tools/armdis.py`. This is the most decisive experiment; it was not done here.

**H4 — SCREENSIZE callback expected at startup (low-medium; unverified).** IwGx registers
S3E_SURFACE_SCREENSIZE at startup (garrulous-moo trace, line 287), and the game registers it twice.
Our HLE never fires it. Both boz and the reference port also never fire it. Since the reference
boots this game without firing it, this is **low**, but it is a free experiment: fire SCREENSIZE once
after registration (`systemData = 0`) and see whether the splash advances.

**H5 — focus or device-state events (low).** PAUSE/UNPAUSE/FOREGROUND are never sent. The reference
never sends them and still leaves the splash, so they are **not** required for the splash. mgsm
only sends PAUSE on focus loss, so not required at startup.

**Not the blocker (checked):**
- Licence server: no `licenseserver/*` file is opened in our run, and no license extension is
  requested beyond `s3eAndroidJNI`/`s3eVFS` (both refused, both asserts return IGNORE).
- Timers: the game never calls `s3eTimerSetTimer`, so nothing waits for a timer we fail to fire.
  `s3eTimerGetMs` is called once per frame and our HLE returns a monotonic clock.
- `s3eDeviceYieldUntilEvent`: the game does not call it in our runs, so the 100 ms cap is not involved.

## 5. Open questions and gaps

- Does the splash wait for touch, for a timer, or for a device-size-dependent layout? Not determined.
- Exact call site (lr) of the spin in section 1.1. Not determined.
- The official SDK version of `s3eGooglePlayGames` dump is unknown (no version marker in the .ii).
  The surface and pointer headers are not in that dump, so their numbers are community-grade.
- The OS id (18 vs 19), the language/country keys (0x24/0x25, not in the dump) and the pixel type
  (key 3: boz 0x422 vs reference 4) must be checked against `libs3e_android.so` before editing HLE.
- The reference port and boz disagree on which device-size keys exist; both are community-grade.

## 6. Suggested experiments for the main session (in order)

1. Make `s3eSurfaceGetInt` return the window size for keys 4/5 (and 0, 12 / 1, 13) and the pixel type for key 3, then rerun: does the splash advance?
2. Dispatch Pointer BUTTON and MOTION callbacks from the frame pump (never reentrantly), click the window during the splash, rerun.
3. Fire SCREENSIZE once after registration, rerun.
4. Log the lr of the first 10 `s3eThread.GetCurrent` calls after `splash_sims.png` and disassemble there (`tools/armdis.py`).
5. Check `libs3e_android.so` for the OS-id comparison before changing 18 → 19.

## 7. Files used

- Our code: `src/host.cpp` (CallbackFire, HostPump, TimerSet), `src/hle/device.cpp`, `src/hle/egl_gl.cpp`
  (`HLE(eglSwapBuffers)`, `HLE(s3eSurfaceGetInt)`), `src/hle/input.cpp`, `src/hle/debug_ext.cpp`.
- Our run outputs: `refs/raw/our-run-stats-20s.txt`, `refs/raw/our-run-debug-20s.txt`.
- Official SDK dump: `refs/raw/marmalade-SDK-s3eGooglePlayGames_register.ii.txt`, `refs/raw/marmalade-SDK-s3eDeviceProperty.txt`.
- Community: `refs/raw/boz-vita_s3e_compat.h.txt`, `refs/raw/boz-vita_s3e_compat.c.txt`,
  `refs/raw/marmalade-sdl_SDL_s3evideo.c.txt`, `refs/raw/garrulous-moo_iwtrace.txt`.
- References: `refs/fab-sims3/loader/src/s3e_gl.c`, `refs/fab-sims3/loader/src/s3e_runtime.c`,
  `refs/mgsm/mgs_native/runtime.cpp`, `refs/Marmalade-Modding/docs/misc/IwS3ERead.h`.
