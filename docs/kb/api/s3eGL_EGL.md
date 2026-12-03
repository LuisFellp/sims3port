# s3eGL and EGL (GL ES context, present)

Confidence: EGL/GL signatures **official** (Khronos headers in `refs/khronos/egl.h`, `gl.h`, `gl2ext.h`, `gl32.h`, fetched from the KhronosGroup registries; see `tools/gen_api.py`); the s3eGL properties **community** (boz); behaviour of `eglSwapBuffers` as a pump point **community** (reference port). Our HLE: `src/hle/egl_gl.cpp`.

Sources:
- Khronos headers in `refs/khronos/` (local copy; upstream KhronosGroup registries).
- boz `source/marmalade/s3e_compat.c` 9013–9033 (s3eGL props and callbacks): https://github.com/devnoname120/boz-vita/blob/HEAD/source/marmalade/s3e_compat.c
- boz header `s3e_compat.h` 499–508 (`s3eGLProperty`, `s3eGLCallback`).
- fab reference `s3e_gl.c` 757–770 (`host_eglSwapBuffers` is the frame pump) and 1017–1030 (wrapper trap): https://github.com/fabriciodutra649-bot/The-Sims-3-Android-port (8aa4a53)
- Our imports: 163 GL ES 2/3, 64 GL ES 1, 19 EGL (`docs/api-inventory.md`, `NOTES.md` Phase 2).

## s3eGL functions and enums

| item | value / signature | source | our HLE |
|---|---|---|---|
| `s3eGLProperty`: VERSION | 0 | boz 499–508 | `s3eGLGetInt(0)` returns `0x200` (GLES 2.0) |
| `s3eGLProperty`: EGL_VERSION | 1 | boz | returns `0x104` (EGL 1.4) |
| `s3eGLProperty`: MUST_SUSPEND | 2 | boz | returns 0 |
| `s3eGLCallback`: SUSPEND=0, RESUME=1 | boz 505–508 | `s3eGLRegister` stores; **never fired** |
| `s3eGLRegister` / `s3eGLUnRegister` | boz 9030–9032 | stored, never fired |
| `s3eGLGetNativeWindow` | import | returns 1 |

## EGL and GL entry points we implement (egl_gl.cpp)

- Display/config/context: `eglGetDisplay` (returns a fixed handle), `eglInitialize` (writes 1.4),
  `eglGetConfigs`, `eglGetConfigAttrib`, `eglBindAPI`, `eglCreateContext` (client version from attribs),
  `eglCreateWindowSurface`, `eglMakeCurrent` (`SDL_GL_MakeCurrent` only when a context is passed),
  `eglGetCurrent*`, `eglQueryContext` (EGL_CONTEXT_CLIENT_VERSION 0x3098, CONFIG_ID 0x3028,
  CLIENT_TYPE 0x3097 → 0x30A0, RENDER_BUFFER 0x3086 → 0x3084), `eglQueryString` (vendor/version/extension
  strings `"Sims3Port"`, `"1.4 Sims3Port"`, empty extensions, `OpenGL_ES` for 0x308D), `eglGetProcAddress`
  (returns our trampoline for names that are imports, NULL otherwise), `eglGetError`, `eglTerminate`,
  `eglDestroySurface`, `eglDestroyContext`.
- **`eglSwapBuffers`**: `HostSwap()` (optional screenshot, `SDL_GL_SwapWindow`), then `HostPump()`
  (input and timers). Our HLE fires due timers from here (`HostPump`), which matches the reference.
  Official: `eglSwapBuffers` is the EGL call for present; the SDK's own s3eSurface present path is not used by
  this game (`s3eSurfaceShow` is never called in our runs).
- GL calls: our HLE forwards to the host GL through `GlProc()` (SDL GL loader). `tools/gen_gl.py` is the
  generator for these bindings (its input headers were not re-checked in this pass).

## Observations (our run)

- GL context created as client version 2, host reports `OpenGL ES 3.2.0 … AMD Radeon RX 9070 XT`
  (`run/sims3port.log`). Community: SDL2 context creation on Windows is not in any community source here.
- `eglGetProcAddress("glIsVertexArrayOES")` returns NULL (logged).
- Per-frame counts: `eglSwapBuffers` 443 in 20 s (`refs/raw/our-run-stats-20s.txt`).

## Gaps

- The reference port treats `eglSwapBuffers` as a pump point; the official runtime's ordering is not
  documented. Inferred from the reference.
- GL ES 1 vs ES 2 selection: `app.icf` `SysGlesVersion=2` (ours).
- ANGLE / EGL-on-D3D: not researched.
