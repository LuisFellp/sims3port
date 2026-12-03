# IwGx / IwGL (Marmalade GL wrapper, game-side)

Confidence: IwGx **community** (trace and sample code); the claim that IwGx is linked into the game image rather than imported is **measured** from our import table. Our HLE does not implement IwGx; it implements the GL and EGL calls IwGx makes.

Sources:
- Our imports: `docs/api-inventory.md` contains **no** `IwGx*`/`Iw2D*`/`IwGL*` names (grep count 0). The game imports only `gl*`, `egl*` and `s3e*` (`NOTES.md`, Phase 2: 227 gl, 13 egl, 94 s3e). So IwGx is linked into the game's own image.
- IwGx trace (Marmalade simulator, Windows): https://github.com/jjhartmann/garrulous-moo/blob/HEAD/build_stage1_vc14/iwtrace.txt (raw `refs/raw/garrulous-moo_iwtrace.txt`). Lines 287–290: `GX_VERBOSE: Registering for S3E_SURFACE_SCREENSIZE callback`, then `SURFACE: s3eSurfaceSetup ... blit=4`.
- Same trace family: https://github.com/esperstrong/MonkFlipp (`MonkFlip/build_monkflip_vc12x/iwtrace.txt`, line with the same registration).
- ImGui Marmalade example (IwGx use: `IwGxInit`, `IwGxSetColClear`, `IwGxClear`, `IwGxSwapBuffers`), historical mirror: https://skia.googlesource.com/external/github.com/ocornut/imgui/+/cb38caeda402e5b32c67b1c61ffe3e0b123b5651/examples/marmalade_example/main.cpp
- Habr 161849 (IwGxInit / Iw2DInit / IwGxClear / Iw2DSurfaceShow order): https://habr.com/en/articles/161849
- Our run: `IwGx` config flags read through `s3eConfigGetInt` (`[D][config] GetInt [GX] ...`, 145 calls, all "not set") — see `s3eConfig.md`.

## Functions observed (as named in the community samples)

| IwGx call | observed effect | source |
|---|---|---|
| IwGxInit | the garrulous-moo trace shows `s3eSurfaceSetup` calls during init (lines 18–21, 178–179) — exact IwGxInit internals not shown | Habr, garrulous-moo trace (community) |
| IwGxSetColClear(r,g,b,a) | clear colour | ImGui sample |
| IwGxClear(flags) | `glClear` (our stats: `glClear` 107) | ImGui sample |
| IwGxSwapBuffers | ends in `eglSwapBuffers` (inferred: our stats show no `IwGx*` import, and `eglSwapBuffers` is called once per frame) | ImGui sample, inferred |
| IwGxFlush | not observed in our imports | — |
| IwGxGetScreenWidth/Height | reads the surface size (Habr/My2DGame) — these come from `s3eSurfaceGetInt` keys 4/5 in our code path (`blocker-splash.md`, H2) | inferred |
| Iw2DInit / Iw2DSurfaceShow | Iw2D path (not used by this game per our imports) | Habr, Marmalade sample |

## Notes

- Because IwGx is inside the image, the HLE sees only the underlying `gl*`/`egl*` calls. Any IwGx-level
  behaviour (state caching, `[GX]` flags) must be inferred from those calls.
- The `[GX] DisableSurfaces`, `AllowFBOSurfaces`, `Power2Surfaces`, `RGB888Surfaces` flags are read at
  startup and are not set in `app.icf`/`s3e.icf`; their meaning is not documented in any source found.

## Gaps

- No IwGx header in our dumps (IwGx.h not found in `marmalade/*` `.ii` dumps; search quota ran out).
- IwGx internals (texture/vertex-buffer policy, FBO use) not documented.
