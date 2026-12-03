# Marmalade / S3E knowledge base — index

Scope: the Marmalade (Airplay) s3e runtime as used by "The Sims 3" (XE3U v4.40.0, SDK 8.6.1 per
`libs3e_android.so`), for the native Windows port. Priority 1 is the splash blocker:
`docs/kb/blocker-splash.md` (summary at top).

Confidence labels:
- **official** — text from an SDK header or a sample published in a `marmalade` GitHub org repo,
  or the game binary itself (address given).
- **community** — other public code or write-ups (ports, forks, forum posts). Behaviour claims from
  community code are not guaranteed to match the SDK.
- **inferred** — our own reasoning from the above, or from our own test runs. Not verified against a
  source.

Raw copies (gitignored): `refs/raw/`. Our own run outputs: `refs/raw/our-run-*.txt`.

## Topics

| topic | source (URL or file path) | confidence | gaps |
|---|---|---|---|
| s3eDevice: prototypes (`s3eDeviceYield`, `YieldUntilEvent`, `Register`, `CheckQuitRequest`, `CheckPauseRequest`, `Exit`) | https://github.com/marmalade/s3eGooglePlayGames/blob/HEAD/build_s3egoogleplaygames_android_linux_scons_arm/s3eGooglePlayGames_register.ii (lines 731–842, 1187–1236); raw `refs/raw/marmalade-SDK-s3eGooglePlayGames_register.ii.txt` | official (prototypes) | SDK version of dump unknown; comments stripped by preprocessor, so no official prose semantics |
| s3eDeviceCallback enum (PAUSE=0, UNPAUSE=1, EXIT=2, BACKGROUND=22, FOREGROUND=23, ...) | same .ii (lines 766–1106) | official | none for the values |
| s3eDeviceProperty / OSID enums | same .ii (lines 312–570); raw `refs/raw/marmalade-SDK-s3eDeviceProperty.txt` | official | OS_ID_ANDROID = 19 in dump vs 18 used by our HLE and boz-vita — conflict unresolved |
| s3eDeviceYield / YieldUntilEvent semantics (when pumps run, what yield means) | `refs/fab-sims3/loader/src/s3e_runtime.c:228-258` (fab, pinned 8aa4a53); `devnoname120/boz-vita` `s3e_compat.c` ~7790–7830; `franciscoclou/shadowfight2-vita` `src/s3e/device.c` (raw `refs/raw/franciscoclou_shadowfight2-vita_device.c.txt`) | community (ports) | no official prose text; "callbacks dispatched inside yield" is community-consistent, not SDK-documented |
| s3eDebug: callbacks, `s3eErrorShowResult`, `s3eDebugAssertShow` | same .ii (lines 136–240); boz `s3e_compat.c:10298-10323` | official (enums), community (behaviour) | assert dialogs on device not covered |
| s3eTimer: `s3eTimerSetTimer` one-shot, re-arm pattern | `marmalade/sdl` `upstream/src/timer/s3e/SDL_timer.c` (raw `refs/raw/marmalade_sdl_SDL_timer.c.txt`, `timerCallback` re-arms); `marmalade/simplemenu` `src/smFeatures.cpp` (re-arm); fab `s3e_runtime.c:168-186, 125-150`; boz `s3e_compat.c:8316-8340` | official-org code + community | no official prose; repeat vs one-shot inferred from re-arm usage |
| s3eTimer: `s3eTimerGetMs/UST/UTC/LocaltimeOffset`, `S3E_TIMER_RESOLUTION` | boz `s3e_compat.c:8273-8320`, `s3e_compat.h:162` | community | none significant |
| s3eSurface: `s3eSurfaceGetInt` keys (DEVICE_WIDTH=4, DEVICE_HEIGHT=5, PIXEL_TYPE=3, BLIT_DIRECTION=8, DEVICE_BLIT_DIRECTION=11) | boz `s3e_compat.h:427-449`; `refs/Marmalade_SDL2/Marmalade2SDL/include/s3e.h:121-140`; shadowfight2-vita `device.c:387-389` (keys 0/4/12/16 width) | community (three independent ports agree on 4/5) | key 3 PIXEL_TYPE value: boz RGB565=0x422 vs fab returns 4 — conflict |
| s3eSurface: callbacks COPYUP=0, SCREENSIZE=1, SCREEN_ROTATE=2 | boz `s3e_compat.h:492-496` | community | exact firing rules for SCREENSIZE not documented in any source we found |
| s3eSurfaceSetup / Show / Ptr / Register | boz `s3e_compat.c:8954-9011`; `marmalade/sdl` `SDL_s3evideo.c` (raw `refs/raw/marmalade-sdl_SDL_s3evideo.c.txt`, lines 150, 350, 417) | official-org code + community | game never calls `s3eSurfaceShow` in our runs |
| s3ePointer: callbacks (BUTTON=0, MOTION=1, TOUCH=2, TOUCH_MOTION=3, WHEEL=4), `s3ePointerEvent` / `s3ePointerTouchEvent` structs | boz `s3e_compat.h:330-411` | community | — |
| s3ePointer: game consumes touch only via callbacks | `refs/fab-sims3/loader/src/s3e_gl.c:757-770` (measured in reference) | community (measured) | — |
| s3eKeyboard: KEY_EVENT / CHAR_EVENT, `s3eKeyboardEvent` struct, `s3eKey` enum | boz `s3e_compat.h:238-328` | community | full key list not transcribed |
| s3eMemory: `S3E_MEMORY_*` props, user mem manager | boz `s3e_compat.h:128-137`, `s3e_compat.c:6164-6230` | community | heap-id semantics (what HEAP 0/2/6 mean) unknown |
| s3eFile: user file system struct, read/seek/list | boz `s3e_compat.h:113-127`, `s3e_compat.c:8382-8950`; repo `docs/dz-format.md` (ours) | community | derbh/DTRZ mount details in `docs/dz-format.md` |
| s3eConfig: `s3eConfigGetString/Int/Hash` | boz `s3e_compat.c:6241-6350`; our `src/hle/config.cpp`; fab `s3e_config.c` (not read in depth) | community | `.icf` format details in `docs/s3e-format.md` (ours); not cross-checked to an SDK doc |
| s3eSound / s3eSoundChannel / s3eAudio | boz `s3e_compat.c:9833-10280`; `s3e_compat.h:524-570` | community | channel callback timing, PCM format not fully read |
| s3eGL / EGL / GLES context | boz `s3e_compat.c:9013-9033` (GL props); ours `src/hle/egl_gl.cpp`; Khronos headers in `refs/khronos` | official (Khronos) for GL/EGL; community for s3eGL | eglSwapBuffers ordering vs s3e pump only from fab/mgsm |
| s3eThread (ext 0xcc0b4a28) slot table | ours `src/hle/ext_thread.cpp` (comment cites fab + OlhaGatito measurements); fab `s3e_runtime.c:1984-2300` | community (measured in reference) | slots 0–2, 5–8, 10, 15–19 never observed |
| s3eExt / EDK (`s3eExtGetHash`, `s3eEdkCallbacks`) | boz `s3e_compat.c:10323`; `unitpoint/monsterhome` and `marmalade/*` `.ii` dumps (s3eEdkCallback enum, `s3eGooglePlayGames.ii` lines 2016+) | official (enum from dump) | our table of EDK hashes not built |
| IwGx / IwGL (IwGxInit, IwGxSwapBuffers, IwGxClear, IwGxSetColClear) | `ocornut/imgui` example (historical, mirror `skia.googlesource.com/external/github.com/ocornut/imgui/+/cb38cae.../examples/marmalade_example/main.cpp`, summarised via WebFetch); garrulous-moo iwtrace (`refs/raw/garrulous-moo_iwtrace.txt`) | community | IwGx internals not documented anywhere we found |
| Main loop order (Marmalade apps) | `marmalade/Made_With_Marmalade_in_minutes` `My2DGame/src/main.cpp`; ImGui marmalade example (above); Habr 161849 (Russian) | official sample + community | see `docs/kb/loop.md` |
| Accelerometer | used per frame by game (our stats); HLE in `src/hle/input.cpp` returns 0 | inferred | not documented here |
| Loader / XE3U image | `docs/s3e-format.md`, `tools/s3e_dump.py` (ours); `refs/Marmalade-Modding/docs/misc/IwS3ERead.h` (community, Ghidra struct dump) | inferred from our analysis + community | — |
| DTRZ / .dz / derbh | `docs/dz-format.md` (ours); `refs/Marmalade-Modding` `docs/` (Dzip format.md); `refs/fab-sims3/loader/src/derbh.c` | community | not re-read here |
| .icf / .group formats | `docs/s3e-format.md`; `refs/Marmalade-Modding` `group_split.py` | community / inferred | not read in depth |
| ARM EABI soft-float (AAPCS), Thumb interworking | `tools/armdis.py`, `src/emu.cpp` (ours) | inferred | Khronos/ARM specs not fetched |
| Unicorn API (uc_mem_map_ptr, hooks, uc_emu_stop) | `src/emu.cpp` (ours); unicorn 2.1.4 in `vcpkg.json` | official (library docs, not fetched) | not fetched |
| so_loader-style ports (Android/Vita/PC) | `devnoname120/boz-vita` (Vita, XE3U); `franciscoclou/shadowfight2-vita`; `Producdevity/cod-boz-port` and `ZappaVinny/boz-redux` (s3e shims in C); `KiddRwxSsj/biohazardDE-3ds` (3DS, `source/device.c`) | community | licence/status of each not verified; none boots the Sims 3 verified here |

## Per-module files

- `docs/kb/loop.md` — main loop order, when callbacks fire.
- `docs/kb/api/s3eDevice.md`, `s3eTimer.md`, `s3eSurface.md`, `s3ePointer.md`, `s3eKeyboard.md`, `s3eDebug.md`,
  `s3eMemory.md`, `s3eFile.md`, `s3eConfig.md`, `s3eSound.md`, `s3eAudio.md`, `s3eGL_EGL.md`,
  `s3eExt_EDK.md`, `s3eThread.md`, `IwGx_IwGL.md`.

## Coverage (search terms and places tried, and what is exhausted)

Searches done 2026-12-03.

**Web search (WebSearch tool):** English queries on `s3eDevice.h`, `S3E_DEVICE_PAUSE`,
`S3E_SURFACE_SCREENSIZE`, `s3eSurfaceRegister`, `s3eDeviceRegister`, `S3E_DEVICE_BACKGROUND`,
`S3E_SURFACE_DEVICE_WIDTH`, "Marmalade SDK s3eDeviceYield main loop tutorial", "s3ePointer callback vs
polling". Chinese, Russian and Japanese/Korean/Spanish-mixed queries on `s3eDeviceYield`,
`s3ePointerRegister`, `s3eSurfaceRegister`. Result: mostly unrelated SDK hits; useful: Habr 161849
(Russian, Marmalade touch callbacks and main loop). Not exhausted: Japanese, Korean, Spanish and
Portuguese queries returned nothing usable; Portuguese (the user's language) was not searched
beyond the local refs.

**GitHub code search (`gh search code`, the authenticated CLI):** `S3E_SURFACE_DEVICE_WIDTH`,
`S3E_DEVICE_PAUSE`, `S3E_SURFACE_SCREENSIZE`, `S3E_DEVICE_EXIT`, `S3E_DEVICE_YIELD`,
`S3E_SURFACE_RESIZE_PENDING`, `enum s3eSurfaceCallbackType`, `s3eTimerSetTimer(`,
`s3eDeviceYieldUntilEvent(`. Two later queries did not complete: `depot/sdk/main/s3e/h/s3eSurface.h`
(no results) and `s3eSurface.h S3E_SURFACE_SCREENSIZE` restricted to `.ii` (the CLI reported a rate
limit). The code-search quota was then at 29 remaining and reset later. Remaining headers
(s3eSurface.h, s3ePointer.h, s3eTimer.h, s3eFile.h, s3eMemory.h, s3eConfig.h, s3eSound.h, s3eAudio.h,
IwGx.h) were **not** found as preprocessed dumps. Next step when quota resets: search `depot/sdk/main/s3e/h/` and
`sdk/main/s3e/h` in `.ii` files by name, one header at a time.

**GitHub org listing (`gh search repos --owner marmalade --limit 100`):** the first 100 results were
listed by name (`sdl`, `Web-Marmalade`, `s3eGooglePlayGames`, `Made_With_Marmalade_in_minutes`,
`s3eSoundPool`, `s3eAudioFocus`, `libjpeg`, `iwhttp`, `simplemenu`, `project-ball`, ...). Their
`.ii` dumps were the official-header source; `marmalade/sdl` gave official-org runtime code.
The listing was capped at 100, so the org may hold more. Not exhausted: most `marmalade/*` repos
were not read.

**Local repos (refs/):** `fab-sims3` (pinned 8aa4a53), `The-Sims-3-Android-port` (same code),
`mgsm`, `Marmalade-Modding`, `Marmalade_SDL2`, `S3ELoader`, `resident-evil-degeneration-arm64`,
`need-for-speed-shift-Android-Port`. Read: the parts cited above. Not exhausted: fab `s3e_file.c`,
`s3e_config.c`, `s3e_input.c`, `s3e_audio.c` (only grepped).

**Web pages:** `docs.madewithmarmalade.com`, `airplaysdk.com` and `web.archive.org` snapshots were
**not** reachable (WebFetch refused `web.archive.org`; the live docs domain was not fetched
successfully in this session). This is the biggest gap: no official prose for any s3e function.

**Ports found (community, snowball):** `devnoname120/boz-vita`, `franciscoclou/shadowfight2-vita`,
`Producdevity/cod-boz-port`, `ZappaVinny/boz-redux`, `KiddRwxSsj/biohazardDE-3ds`,
`OldAntelopes/Antiquated-Engine`, `EnmaniacSoftware/ege`, `insurgentgames/Skeleton-Key-Marmalade`,
`mrmop/AppEasyCoreSDK`, `shephertz/AppWarpMarmaladeSource`, `agramonte/s3eAmazonAds-Additions`. Their
callback code was used as evidence of usage only.

**Not searched yet:** YouTube/video talks, Reddit, StackOverflow, papers, Tizen/Vita/3DS-specific
Marmalade docs, the Marmalade forum archive, and any Portuguese-language sources.
