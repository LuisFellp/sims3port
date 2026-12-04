# Marmalade / S3E knowledge base — index

Scope: the Marmalade (Airplay) s3e runtime as used by "The Sims 3" (XE3U v4.40.0, SDK 8.6.1 per
`libs3e_android.so`), for the native Windows port. Priority 1 is the splash blocker:
`docs/kb/blocker-splash.md` (summary at top).

Confidence labels:
- **official** — text from an SDK header or a sample published in a `marmalade` GitHub org repo,
  the game binary itself (address given), or a vendor reference page (Marmalade Doxygen, archived; the
  snapshot date is in the URL). Vendor pages are 2011–2013; SDK 8.6.1 (2017) is newer, so check enum values
  against the SDK header when one is found.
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
| s3eSound: channels, PCM format, `S3E_SOUND_*` / `S3E_CHANNEL_*` enums, callbacks | **official** Doxygen, `group__soundapigroup` (2013 snapshot, `web.archive.org/web/20130901051618id_/...`); raw `refs/raw/marmalade-doxy-soundapigroup.html` | official (vendor docs, archived) | `NUM_CHANNELS` value; SDK 8.6.1 header not checked |
| s3eAudio: `s3eAudioPlay` repeat, `S3E_AUDIO_*` enums, codec values, STOP timing | **official** Doxygen, `group__audioapigroup` (2013-05-09 snapshot); raw `refs/raw/marmalade-doxy-audioapigroup.html` | official (vendor docs, archived) | volume default device-dependent; SDK 8.6.1 not checked |
| s3eKeyboard: `s3eKey` numbers, key-state bits, KEY_EVENT timing | **official** Doxygen, `group__keyboardapigroup` (2012-11-30 snapshot); raw `refs/raw/marmalade-doxy-keyboardapigroup.html`; numbers are implicit positions (no `=` in the reference) | official names, **inferred** numbers | Abs keys conflict with boz (130+ vs 200+) and with our `input.cpp` (208/210); needs SDK header |
| Android Back key | Habr 161849 part 2 (Russian, 2012, GlukKazan): `s3eKeyBack` + `s3eKeyAbsBSK` | community | single author |
| marmalade/sdl audio and key-table source | `marmalade/sdl` `upstream/src/audio/s3e/SDL_s3eaudio.c`, `upstream/src/video/s3e/SDL_s3eevents.c` (raw `refs/raw/marmalade-sdl_SDL_s3e*.txt`) | official (org code) | — |
| Boot licence check (LVL) and `licenseserver/*.txt` | APK `apk/AndroidManifest.xml` (CHECK_LICENSE permission); Google LVL reference `developer.android.com/google/play/licensing/licensing-reference` | official (Google) + measured (APK) | which code path shows the screen is not traced; no Marmalade-specific doc |
| softkey image | `apk/assets/softkey` (blue gradient, 667x50, no text); see `docs/kb/boot-license-softkey.md` | measured | how the game draws it not traced |
| ARM32 on x86-64 alternatives and prior art (dynarmic A32 API, forks, MSVC status; Unicorn pitfalls P1-P10; static recomp ARM32; soft-float/NaN) | `docs/kb/arm-on-x64.md`; dynarmic `lioncash/dynarmic` (0BSD, frozen 2024-03), `azahar-emu/dynarmic`, `Vita3K/dynarmic`; `dima-xd/armbat` (A32 JIT on arm64 Android); `Adriansyah101/GTRacingMotorAcademy-PC-Port` (ARMv7 static recomp); unicorn 2.1.4 `uc.c`, `qemu/softmmu/cpus.c` (verified at tag 2.1.4); unicorn issues 2341, 2495, 2290, 2489 | official (dynarmic/Unicorn source), community (armbat, GT Racing, forum benchmark), inferred (recommendations) | no published A32 dynarmic-vs-Unicorn numbers; no MSVC build of dynarmic tried; NaN hex constants not from ARM ARM; Lime3DS/Eden/SkyEye not found |
| ARMv5TE vs dynarmic A32 vs melonDS/DeSmuME ARM9 vs Unicorn/QEMU A15 (alignment, LDM/STM, PC writes, DSP, CLZ, flags, v6-on-v5); 44 test vectors | `docs/kb/armv5-vs-dynarmic.md`; dynarmic `build/deps/dynarmic/src/dynarmic/frontend/A32/` (translate/impl, a32_ir_emitter.cpp, decoder/arm.inc); melonDS `refs/raw/melonds-src/` (@8818c4fe); DeSmuME `refs/raw/desmume-src/arm_instructions.cpp.txt` (@b549f71b); QEMU `refs/raw/unicorn-2.1.4-qemu-arm/translate.c.txt` (tag 2.1.4); jsmolka gba-tests `refs/raw/jsmolka-gba-tests/` (@a7113b67); mic ARMwrestler `refs/raw/armwrestler-mic/` (@9702182b) | source (local line refs) + test-rom (ARM7 GBA, ARMwrestler DS); ARM ARM text not retrieved | no ARM ARM text (DDI0100E/DDI0406) and no GBATEK alignment section; SWP alignment under detect_misaligned unverified; no vector run on hardware or in dynarmic/Unicorn |
| FSR / FidelityFX SDK 2.4 inputs (Upscaling 4.1.2 and 3.1.6, Frame Generation 4.0.2 / Swapchain 4.0.0 / 3.1.x, Vulkan, Anti-Lag 2 via `VK_AMD_anti_lag`, AFMF 2, ANGLE VkImage export, SDK licence) | `docs/kb/fsr-sdk-inputs.md` (sources S1-S24 listed inside); GPUOpen-LibrariesAndSDKs/FidelityFX-SDK @ v2.4.0 docs and headers (raw `refs/raw/fsr-sdk-2.4.0/`); Khronos `vk.xml` and `VK_AMD_anti_lag` proposal (raw `refs/raw/khronos-anti-lag/`); ANGLE extension specs and `ImageVk.cpp` (raw `refs/raw/angle/`); GPUOpen Anti-Lag 2 and FSR 2.4 news (raw `refs/raw/amd-antilag/`) | official (AMD GPUOpen SDK v2.4.0 docs and headers; Khronos registry; ANGLE source); AFMF 2 secondary only (amd.com unreachable) | AFMF 2 official pages not read; RX 6000 FSR 4 support conflicts between release notes and 4.1.2 doc (needs hardware test); ANGLE GL-texture EGLImage export not tested; SDK licence needs legal review for GPL-2.0-or-later |

## Per-module files

- `docs/kb/loop.md` — main loop order, when callbacks fire.
- `docs/kb/boot-license-softkey.md` — licence screen strings, LVL result codes, softkey asset.
- `docs/kb/api/s3eDevice.md`, `s3eTimer.md`, `s3eSurface.md`, `s3ePointer.md`, `s3eKeyboard.md`, `s3eDebug.md`,
  `s3eMemory.md`, `s3eFile.md`, `s3eConfig.md`, `s3eSound.md`, `s3eAudio.md`, `s3eGL_EGL.md`,
  `s3eExt_EDK.md`, `s3eThread.md`, `IwGx_IwGL.md`.
- `docs/kb/arm-on-x64.md` — ARM32 on x86-64 alternatives (dynarmic, other cores, static recomp, Unicorn pitfalls, prior ports, soft-float).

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

### Second pass (2026-12-03, audio / sound / keyboard / boot licence)

**Wayback CDX (`web.archive.org/cdx/search/cdx`, works; first call returned 503, later calls returned 200):**
- `madewithmarmalade.com/*` (3,000 rows; 1,245 pages with s3e/Iw/api/forum/doc in the URL). Found the 2011
  `devnet/docs?url=/api/s3eapidocumentation/*.html` pages (JS shell only) and `devnet/forum/<slug>` threads (1,186
  unique in the first 3,000 rows). No forum slug matched audio, sound, keyboard, licence or softkey.
- `madewithmarmalade.com` domain filter on `thread`, `s3e*.html`, `group__*`: the **Doxygen reference** is archived
  under `api.madewithmarmalade.com/group__*.html` and `docs.madewithmarmalade.com/native/api_reference/api/group__*.html` (401 group rows across both hosts; 2012–2013 snapshots).
  Fetched: sound, audio, keyboard (`refs/raw/marmalade-doxy-*.html`). Listed but **not read**: thread, surface,
  pointer, timer, device, file, memory, config, debug, `s3egroup`, `derbhgroup`, `edkgroup`, `iwaudiocapturegroup`.
- `madewithmarmalade.com/*licen*`: zero rows. `licen|softkey|billing` filter: no output (retry failed).
- Also archived: `docs.madewithmarmalade.com/native/api_reference/api/group__threadapigroup.html` (2013-03-08 snapshot) listed, not read.
- Old DNS: `docs.madewithmarmalade.com`, `madewithmarmalade.com`, `devnet.madewithmarmalade.com` do **not**
  resolve from this machine (getaddrinfo fails). The only route to them is the archive.

**GitHub (`gh search code`, authenticated; `gh api rate_limit` showed 4,999 core / 30 search remaining):**
`s3eThreadCreate`, `s3eThreadGetCurrent`, `s3eThreadAvailable`, `s3eThreadCondWait`, `s3eThreadYield`,
`0xcc0b4a28`, `cc0b4a28`, `s3eThreadLockAcquire` (thread, deprioritised; no official `s3eThread.h` in the results),
`s3eKeyAbsBSK`, `s3eKeyAbsASK`, `s3eKeyNumPadEnter`, `S3E_AUDIO_CODEC_MP3`, `S3E_CHANNEL_END_SAMPLE`,
`s3eSoundChannelRegister`, `licenseserver`, `softkey`, `s3eLicenseCheck` (0 hits), `IwLicense`.
Fetched via `gh api`: `marmalade/sdl` `upstream/src/audio/s3e/SDL_s3eaudio.c` and `upstream/src/video/s3e/SDL_s3eevents.c`.
Not searched: `.ii` dumps for `s3eSound*`, `s3eAudio*`, `s3eKeyboard*` (the first pass covered `s3eKeyboardRegister` only); GitLab, Codeberg, SourceForge, gists.

**WebSearch (standard mode):** "Marmalade SDK s3eThread s3eThreadCreate s3eThreadLockAcquire documentation" (SDL and Starboard only);
"Marmalade s3eSoundChannelPlay s3eSoundGetFreeChannel stackoverflow" (Packt book, cocos2d forum: raw PCM only);
"Marmalade SDK s3eKeyboard s3eKeyBack ... reddit OR forum" (Tizen forum, SO 18174721, Habr); "Marmalade Android app licenseserver / Checking license LVL" (Google LVL pages only).

**WebFetch:** `docs.madewithmarmalade.com` (does not resolve); Habr 161849 (read); Google LVL reference (read); SO 18174721 via
kiwix mirror (401) and stackoverflow.com (refused); Tizen `developer.tizen.org/node/4057` (redirects to another site; archive has no snapshot).

**YouTube (WebSearch, `allowed_domains=youtube.com`):** "Marmalade SDK tutorial s3eAudioPlay mp3". Ten titles returned (getting
started, Hello World, "Tutorial 5 - Audio & Sound Effects Android C++ Marmalade", "How to Get a Free Marmalade SDK License"). No snippet
mentions `s3eAudioPlay` or MP3. Videos not watched; transcripts not fetched.

**Reddit:** blocked. WebSearch refuses `reddit.com` (HTTP 400, not accessible to the agent). `reddit.com/search.json` via curl returns 403.

**Not covered:** Stack Overflow content (only snippets; the site refuses fetches from here), the Tizen forum (archive absent), the
Portuguese, Chinese, Japanese and Korean sources for audio or keyboard, the Marmalade forum threads on audio (archived titles were
checked, not bodies), and any SDK 8.6.1 header dump for `s3eSound`, `s3eAudio` or `s3eKeyboard`.

### Earlier pass (2026-12-03, first session)

Not exhausted: Portuguese, Japanese, Korean and Spanish queries returned nothing usable; Portuguese (the user's language) was not searched beyond the local refs.
Not exhausted: most `marmalade/*` repos were not read.

### Fourth pass (2026-12-03, ARM32 on x86-64 alternatives: `docs/kb/arm-on-x64.md`)

**GitHub (`gh`, authenticated; core 4999 and search 30 at start):** `gh search repos` for `dynarmic`, `N64Recomp`, `XenonRecomp`, `rexglue`, `static recompiler ARM32`, `static recompilation armv7`, `arm static recompilation thumb`, `gba recompiler`, `nds recompiler arm9`, `ARMv5TE recompiler`, `unicorn static recompile arm`, `ARM32 lifter LLVM`, `3ds arm11`, `eden emulator switch`, `vita3k`, `azahar`, `sudachi`, `skyeye arm emulator`, `pound arm emulator`. `gh search code` for `ArchVersion::v6K`, `ArchVersion::v7A`, `dynarmic` (armbat, Vita3K), `fastmem_pointer`, `page_table`, `rt_call_indirect`, `rt_dispatch_count`, `DefaultNaN`, `FPSCR_DN`, `resume_all_vcpus`, `tb_flush`, `UC_MAX_NESTED_LEVEL`. `gh search issues` on `unicorn-engine/unicorn` for `tb_gen_code`, `until`, `performance slow`, `ctl_flush_tb`, `tb_flush code buffer full`, `emu_start inside hook`, `reentrant emu_start`, `call emu_start from callback`, `uc_emu_start`. Issue bodies read: 2341, 2495, 2290, 2489, 862, 263 (title only for others).

**Repositories read (raw copies in `refs/raw/`, gitignored):** `lioncash/dynarmic` (A32 `config.h`, `a32.h`, `arch_version.h`, README, CI `x86-64.yml`, tree listing); `azahar-emu/azahar` (`.gitmodules`, `src/core/arm/dynarmic/arm_dynarmic.cpp`); `azahar-emu/dynarmic` and `Vita3K/dynarmic` (metadata, commit lists, `tests/unicorn_emu/a32_unicorn.cpp`); `Vita3K/Vita3K` (`vita3k/cpu/src/dynarmic_cpu.cpp`); `dima-xd/armbat` (README, `a32_machine.cpp/.h`, NOTICE); `Adriansyah101/GTRacingMotorAcademy-PC-Port` (README, FIXES.md, `recomp/discover.py`, `recomp/codegen.py`, `runtime/arm_rt.h`, `runtime/rt_jump.c`, `host/core/rt_core.c`, `tests/difftest.py`); `unicorn-engine/unicorn` (README, `docs/FAQ.md`, `uc.c`, `include/uc_priv.h`, `include/unicorn/unicorn.h`, `qemu/softmmu/cpus.c` at master and at tag 2.1.4); `TASEmulators/desmume` (`armcpu.h`); `Cartyrty/ClashRoyaleHLE` (README); `N64Recomp`, `hedge-dev/XenonRecomp`, `lifting-bits/remill`, `lifting-bits/mcsema` (READMEs). Metadata only: `melonDS-emu/melonDS`, `Hydr8gon/NooDS`, `pound-emu/rem`, `zhkl0228/unidbg`, `bsekisser/libarmvm`, `Dwight-Studio/JArmEmu`, `hxdyxd/arm_emulator`, `mtaxot/skyeye-1.2.6_rc1`, `avast/retdec`, `vdwjeremy/jit-bench`.

**Local refs read (no network):** `refs/need-for-speed-shift-Android-Port` (README, `port.json`), `refs/resident-evil-degeneration-arm64` (README), `refs/mgsm` (README, `mgs_native/cpu.h`), `refs/fab-sims3` (README header).

**WebSearch / WebFetch (summaries only, no raw copy):** English queries on dynarmic vs Unicorn benchmark, Vita3K dynarmic performance, box86 direction, azahar/lime3ds/sudachi/eden takedown status, ARM default NaN vs x86 indefinite, Unicorn performance tips, ARM VFP FZ/RunFast vs x86 MXCSR, "Pound" ARM emulator, unidbg dynarmic backend. WebFetch on `gbatemp.net` (403), `citra.azahar-emu.org/wiki/cpu/` (read), `learn.arm.com/learning-paths/cross-platform/floating-point-behavior/` and `.../how-to-2/` (no hex NaN values). Not reached: `merryhime/dynarmic` (404 via gh), `lime3ds` and `sudachi-emu/sudachi` (404 under guessed names), `skyeye-emu/*` (404).

**Not exhausted:** Chinese, Japanese, Korean and Russian sources on dynarmic and unidbg (only English searched); papers (QEMU TCG, Bellard 2005, cited by the Unicorn FAQ; ARM static binary translation papers); YouTube transcripts; Reddit and Stack Overflow (blocked here, as noted above); ARM ARM primary text for default-NaN hex and FPSCR.DN/FZ; any dynarmic MSVC build; any dynarmic-vs-Unicorn A32 benchmark beyond the 2021 forum thread; retdec, XenonRecomp, N64Recomp and NooDS licence/ISA checks; `Lime3DS`, `Eden`, `Citron` repositories.
