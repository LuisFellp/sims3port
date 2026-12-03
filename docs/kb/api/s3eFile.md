# s3eFile

Confidence: signatures **community** (boz); DTRZ/derbh content **inferred + community** (ours and the
reference). Our HLE: `src/hle/file.cpp`.

Sources:
- boz `source/marmalade/s3e_compat.c` 8356–8950 and `s3e_compat.h` 99–127 (user file system callbacks): https://github.com/devnoname120/boz-vita/blob/HEAD/source/marmalade/s3e_compat.c (raw `refs/raw/boz-vita_s3e_compat.c.txt`)
- fab reference `src/s3e_file.c` and `src/derbh.c` (not read in depth): https://github.com/fabriciodutra649-bot/The-Sims-3-Android-port (8aa4a53)
- Ours: `docs/dz-format.md`, `docs/s3e-format.md`.
- Our run file log: `refs/raw/our-run-debug-20s.txt`, `[I][file]` lines in `run/sims3port.log` (quoted in `blocker-splash.md` 1.4).

## Functions

| function | signature | source | our HLE |
|---|---|---|---|
| s3eFileOpen | `s3eFile* s3eFileOpen(const char* filename, const char* mode)` | boz l.8427 | implemented, path mapping to `--game` dir |
| s3eFileOpenFromMemory | `s3eFile* s3eFileOpenFromMemory(void* buffer, size_t bufferLen)` | boz l.8522 | implemented |
| s3eFileClose | `s3eResult s3eFileClose(s3eFile*)` | boz l.8541 | implemented |
| s3eFileFlush | `s3eResult s3eFileFlush(s3eFile*)` | boz l.8559 | not wired |
| s3eFileRead | `size_t s3eFileRead(void* buf, size_t elemSize, size_t n, s3eFile*)` | boz l.8576 | implemented; returns item count |
| s3eFileWrite | `size_t s3eFileWrite(const void*, size_t, size_t, s3eFile*)` | boz l.8627 | implemented |
| s3eFileGetChar | `int32 s3eFileGetChar(s3eFile*)` | boz l.8662 | implemented |
| s3eFilePutChar | `int32 s3eFilePutChar(char, s3eFile*)` | boz l.8667 | not wired |
| s3eFileSeek | `s3eResult s3eFileSeek(s3eFile*, long offset, s3eFileSeekOrigin)` | boz l.8669 | implemented |
| s3eFileTell | `long s3eFileTell(s3eFile*)` | boz l.8700 | implemented |
| s3eFileGetSize | `int32 s3eFileGetSize(s3eFile*)` | boz l.8714 | implemented |
| s3eFileGetFileInt | `int64 s3eFileGetFileInt(const char*, s3eFileStats)` | boz l.8728 | implemented (stat keys in `file.cpp`) |
| s3eFileCheckExists | `s3eBool s3eFileCheckExists(const char*)` | boz l.8813 | implemented |
| s3eFileMakeDirectory / Delete / Rename | boz l.8826, 8839, 8863 | MakeDirectory implemented; Delete/Rename not wired |
| s3eFileListNext / ListClose | boz l.8935, 8919 | not wired |
| s3eFileGetError | `s3eFileError s3eFileGetError()` | boz l.8356 | implemented |
| s3eFileAddUserFileSys | `s3eResult s3eFileAddUserFileSys(s3eFileUserCallbacks*)` | boz l.8382 | accepted: "members served natively" (our run log) |

`s3eFileUserCallbacks` (boz `s3e_compat.h` 113–127): open, read, EOF, seek, tell, close, list-dir,
list-next, list-close, write, delete, and five reserved pointers.

## Observed (our run, info log)

- `HighRes/images/splash_ea.png` opened and served from `obbx/assets` (OK).
- `dlc.dz` requested: not found.
- `HighRes\res.dz` mounted: 679 members (matches `docs/dz-format.md`).
- `/sim3set` read then written under `%APPDATA%\Sims3Port\` (save file).
- No `licenseserver/*` opened.
- Last open: `HighRes/images/splash_sims.png` (`blocker-splash.md`, section 1.4).

## Gaps

- Full `s3eFileOpen` mode and path-normalisation rules (backslash handling) are ours, not SDK.
- derbh/DTRZ details: `docs/dz-format.md`, not re-verified here.
