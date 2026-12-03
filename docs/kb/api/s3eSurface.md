# s3eSurface

Confidence: property numbers **community** (three independent ports agree on DEVICE_WIDTH=4 and
DEVICE_HEIGHT=5; the official `s3eSurface.h` is not in any dump we found). Function signatures
**community** (boz). Our HLE: `src/hle/egl_gl.cpp` (`HLE(s3eSurfaceGetInt)`, `s3eSurfacePtr`,
`s3eSurfaceShow`, `s3eSurfaceRegister`).

Sources:
- boz-vita `source/marmalade/s3e_compat.h` lines 420–500 (raw `refs/raw/boz-vita_s3e_compat.h.txt`) and `s3e_compat.c` lines 8954–9011 (raw `refs/raw/boz-vita_s3e_compat.c.txt`): https://github.com/devnoname120/boz-vita/blob/HEAD/source/marmalade/s3e_compat.h
- `Marmalade_SDL2/Marmalade2SDL/include/s3e.h` lines 121–140 (community reimplementation of the enum): https://github.com/timskillman/Marmalade_SDL2/blob/HEAD/Marmalade2SDL/include/s3e.h
- shadowfight2-vita `src/s3e/device.c` lines 380–415 (raw `refs/raw/franciscoclou_shadowfight2-vita_device.c.txt`): https://github.com/franciscoclou/shadowfight2-vita
- fab reference `src/s3e_runtime.c` lines 1700–1790: https://github.com/fabriciodutra649-bot/The-Sims-3-Android-port (commit 8aa4a53)
- official-org SDL backend `upstream/src/video/s3e/SDL_s3evideo.c` (raw `refs/raw/marmalade-sdl_SDL_s3evideo.c.txt`): https://github.com/marmalade/sdl/blob/HEAD/upstream/src/video/s3e/SDL_s3evideo.c
- garrulous-moo IwGx trace (raw `refs/raw/garrulous-moo_iwtrace.txt` lines 18–21, 287–290): https://github.com/jjhartmann/garrulous-moo

## Functions

| function | signature | source | our HLE |
|---|---|---|---|
| s3eSurfaceGetInt | `int32 s3eSurfaceGetInt(s3eSurfaceProperty)` | boz l.8954 | keys 0/0x10 → width, 1/0x11 → height, 2 → pitch (w*2), 9 → 0, 0xa → 1, **default → 0** |
| s3eSurfaceSetup | `s3eResult s3eSurfaceSetup(s3eSurfacePixelType, uint32 pitch, void* ptr, s3eSurfaceBlitDirection)` | boz l.8991 | returns 0 |
| s3eSurfaceShow | `s3eResult s3eSurfaceShow()` | boz l.8995 | returns 0 (no present) |
| s3eSurfacePtr | `void* s3eSurfacePtr()` | boz l.9002 | allocates a guest RGB565 buffer |
| s3eSurfaceRegister | `s3eResult s3eSurfaceRegister(s3eSurfaceCallback, s3eCallback, void*)` | boz l.9007 | stores; **never fired** |
| s3eSurfaceUnRegister | `s3eResult s3eSurfaceUnRegister(s3eSurfaceCallback, s3eCallback)` | boz l.9011 | removes |

## Enums (community)

`s3eSurfaceProperty` (boz `s3e_compat.h` 427–449; same order in `Marmalade_SDL2` `s3e.h` 121–140):

| key | name | our HLE (`egl_gl.cpp`) |
|---|---|---|
| 0 | WIDTH | width (ok) |
| 1 | HEIGHT | height (ok) |
| 2 | PITCH | width*2 (ok) |
| 3 | PIXEL_TYPE | **0** (wrong or unset; boz returns `surface_pixel_type`, RGB565 = 0x422; fab returns 4) |
| 4 | DEVICE_WIDTH | **0** (BUG: our HLE maps device width to 0x10 instead) |
| 5 | DEVICE_HEIGHT | **0** (BUG: our HLE maps device height to 0x11 instead) |
| 6 | DEVICE_PIXEL_TYPE | 0 |
| 7 | DEVICE_PITCH | 0 (boz returns pitch) |
| 8 | BLIT_DIRECTION | 0 |
| 9 | DISPLAY | 0 (ok: boz 0) |
| 10 | NUM_DISPLAYS | 1 (matches boz 1) |
| 11 | DEVICE_BLIT_DIRECTION | 0 (ok, NORMAL) |
| 12 | DEVICE_WIDTH_QUANTISED | 0 (boz returns width) |
| 13 | DEVICE_HEIGHT_QUANTISED | 0 (boz returns height) |
| 14 | DEVICE_ORIENTATION_LOCK | 0 |
| 15 | GL_MODE | 0 |
| 16, 17 | WIDTH_UNSCALED, HEIGHT_UNSCALED | 0 (boz returns width/height) |
| 18 | UI_SCALE | 0 (boz 1000) |

`s3eSurfacePixelType`: `RGB565 = 0x422`, `RGB888 = 0x445`, `RGB888_3B = 0x435`, `XRGB888 = 0x447`,
`XBGR888 = 0x847` (boz `s3e_compat.h:451-458`).
`s3eSurfaceBlitDirection`: `NORMAL=0, ROT90=1, ROT180=2, ROT270=3, NATIVE=4` (boz 460–466).
`s3eSurfaceCallback`: `COPYUP=0, SCREENSIZE=1, SCREEN_ROTATE=2` (boz 492–496).
`S3E_SURFACE_RESIZE_PENDING` is `(s3eSurfaceCallback)2` in `marmalade/Web-Marmalade`
(`wmClipboard/wmApplication.cpp`, official org; community-grade).

## Evidence

- Official-org SDL backend: `s3eSurfaceSetup(S3E_SURFACE_PIXEL_TYPE_RGB565, 0, NULL, S3E_SURFACE_BLIT_DIR_NATIVE)`
  (`SDL_s3evideo.c:150`), reads `S3E_SURFACE_DEVICE_BLIT_DIRECTION` (172), `S3E_SURFACE_WIDTH/HEIGHT`
  (335–336), and presents with `s3eSurfaceShow()` (417).
- shadowfight2-vita treats 0, 4, 12, 16 as width and 1, 5, 13, 17 as height (`device.c:387-389`).
- garrulous-moo IwGx trace: `SURFACE: s3eSurfaceSetup: PixelType=RGB565 ... blit=4` (line 288), and
  "Registering for S3E_SURFACE_SCREENSIZE callback" (line 287).
- Our run: the game calls `s3eSurfaceGetInt` 19 times, with keys 0x3, 0x4, 0x5, 0xb
  (`refs/raw/our-run-debug-20s.txt` lines 43–44, 86–89). All four return 0 in our HLE. Keys 4 and 5 are
  the device size, so this is the H2 hypothesis in `blocker-splash.md`.
- Reference port (measured, NFS Shift): keys 4/5 returning 0 gave `glViewport(0,0,0,0)` and a white
  screen (`refs/fab-sims3/loader/src/s3e_runtime.c:1741-1755`). Community.

## Fire rules

- COPYUP: boz fires it in `surface_present_display` (`s3e_compat.c:1138-1150`) before presenting, and
  uses the first handler that returns non-zero. Community.
- SCREENSIZE: no community runtime fires it at registration. boz never fires it; the Habr app's
  handler only sets a flag and re-reads the size on the next frame. Community.

## Gaps

- No official `s3eSurface.h` text was found. Key 3 (PIXEL_TYPE) value disagrees: boz 0x422 vs fab 4.
- SCREENSIZE trigger conditions are not documented anywhere we found.
