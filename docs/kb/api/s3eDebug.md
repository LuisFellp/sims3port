# s3eDebug

Confidence: enums **official** (SDK header dump); functions **community** (boz). Our HLE:
`src/hle/debug_ext.cpp`.

Sources:
- Official header dump (`s3eDebug.h`, lines 136–240): https://github.com/marmalade/s3eGooglePlayGames/blob/HEAD/build_s3egoogleplaygames_android_linux_scons_arm/s3eGooglePlayGames_register.ii — raw `refs/raw/marmalade-SDK-s3eGooglePlayGames_register.ii.txt`.
- boz `source/marmalade/s3e_compat.c` 10281–10323: https://github.com/devnoname120/boz-vita/blob/HEAD/source/marmalade/s3e_compat.c
- Our run: `ASSERT (2): error loading extension: s3eAndroidJNI` and `s3eVFS` (`refs/raw/our-run-debug-20s.txt`).

## Enums (official)

- `s3eDebugCallback`: `S3E_DEBUG_ASSERT = 0`, `S3E_DEBUG_ERROR = 1`, `S3E_DEBUG_CALLBACK_MAX` (dump l.136–160).
- `s3eDebugError`: `NONE=0, PARAM=1, TOO_MANY=2, ALREADY_REG=3, NOT_FOUND=4` (dump l.206–216).
- `s3eErrorShowResult`: `S3E_ERROR_SHOW_CONTINUE = 0`, `STOP = 1`, `IGNORE = 2`, `AGAIN = 3` (dump l.167–181).
- `s3eMessageType`: `S3E_MESSAGE_CONTINUE = 0`, `S3E_MESSAGE_CONTINUE_STOP = 1`, ... (dump l.186+).

## Functions

| function | signature | source | our HLE |
|---|---|---|---|
| s3eDebugRegister / UnRegister | `s3eResult s3eDebugRegister(s3eDebugCallback, s3eCallback, void*)` (dump l.180, l.197) | official | not wired |
| s3eDebugErrorShow | `s3eErrorShowResult s3eDebugErrorShow(s3eMessageType, const char*)` (dump l.219) | official | logs, returns 2 (IGNORE) |
| s3eDebugErrorPrintf | `s3eErrorShowResult s3eDebugErrorPrintf(const char* fmt, ...)` (dump l.226) | official | not wired |
| s3eDebugAssertShow | `s3eErrorShowResult s3eDebugAssertShow(s3eMessageType, const char*)` (dump l.232) | official | logs as `ASSERT (type): msg`, returns 2 (IGNORE) |
| s3eDebugIsDebuggerPresent | boz l.10298 | HLE returns 0 |
| s3eDebugOutputString / TraceLine / Print | boz l.10300–10308 | HLE implemented (logs) |
| s3eDebugGetInt | boz l.10281 | HLE returns 0 |

## Observed

- The game calls `s3eDebugAssertShow` twice in our 20 s run (both for missing extensions). Our HLE returns
  IGNORE (2), so the game continues. Whether the game would retry on AGAIN (3) or stop on STOP (1) is not
  checked. The assert is **not** the likely cause of the splash stall (see `blocker-splash.md`).
- The game calls `s3eDebugTraceLine` once (stats).

## Gaps

- The `s3eDebugErrorShow` / `AssertShow` return value the game expects in each case is unknown.
