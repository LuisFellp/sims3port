# s3eConfig

Confidence: signatures **community** (boz); the `.icf` format **inferred** from our own parse (`docs/s3e-format.md`). Our HLE: `src/hle/config.cpp`.

Sources:
- boz `source/marmalade/s3e_compat.c` 6241–6350: https://github.com/devnoname120/boz-vita/blob/HEAD/source/marmalade/s3e_compat.c (raw `refs/raw/boz-vita_s3e_compat.c.txt`)
- Ours: `docs/s3e-format.md`, `src/hle/config.cpp`; the `.icf` files in `apk/assets/` (`app.icf`, `s3e.icf`).
- Our run: `[D][config] GetInt [...]` lines (145 calls) and `GetString` (7) in `refs/raw/our-run-debug-20s.txt`.

## Functions

| function | signature | source | our HLE |
|---|---|---|---|
| s3eConfigGetString | `s3eResult s3eConfigGetString(const char* group, const char* name, char* value)` | boz l.6241 | implemented |
| s3eConfigGetInt | `s3eResult s3eConfigGetInt(const char* group, const char* name, int* value)` | boz l.6264 | implemented |
| s3eConfigGetError | `s3eConfigError s3eConfigGetError()` | boz l.6300 | not wired |
| s3eConfigGetStringHash | `s3eResult s3eConfigGetStringHash(uint32 hash, char* value)` | boz l.6321 | not wired |
| s3eConfigGetIntHash | `s3eResult s3eConfigGetIntHash(uint32 hash, int* value)` | boz l.6344 | not wired |

## Observed

- `NOTES.md` (ours): "36 ICF values loaded" at startup; `s3eConfigGetString("derbh","autoload")` is a boot call.
- Our debug log: `GetInt [GX] DisableSurfaces -> not set`, `GetInt [gl] VirtualPointerFix -> not set`,
  `GetInt [GX] AllowFBOSurfaces -> not set`, and so on. These are IwGx/IwGL feature flags; the game
  reads many of them and none is set in `app.icf`/`s3e.icf` (ours, from our run). The defaults chosen
  for unset flags therefore matter, and the IwGx flags are not documented in any source we found.

## Gaps

- The meaning of each IwGx config key (`[GX] ...`, `[gl] ...`) is not documented in any source found. Community: none.
- `.icf` binary layout: see `docs/s3e-format.md`.
