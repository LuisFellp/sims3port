# s3eSound (PCM channels)

Confidence: signatures **community** (boz `s3e_compat.c` 9991–10280); imports **ours** (`docs/api-inventory.md` 440–445). Our HLE: **not implemented** (stubs).

Sources:
- boz `source/marmalade/s3e_compat.c` 9991–10280 and `s3e_compat.h` 536–570 (raw `refs/raw/boz-vita_s3e_compat.c.txt`): https://github.com/devnoname120/boz-vita/blob/HEAD/source/marmalade/s3e_compat.c
- fab reference `refs/fab-sims3/loader/src/s3e_audio.c` lines 362–395: END_SAMPLE callbacks are queued at channel release and dispatched only from the frame pump (eglSwapBuffers), never from inside `s3eSoundChannelPlay` (community, measured SIGSEGV reason given in the comment). https://github.com/fabriciodutra649-bot/The-Sims-3-Android-port (8aa4a53)
- `marmalade/sdl` audio backend: `refs/raw/` not fetched.

## Functions

| function | signature | source | our HLE |
|---|---|---|---|
| s3eSoundGetInt | `int32 s3eSoundGetInt(s3eSoundProperty)` | boz l.9991 | stub |
| s3eSoundSetInt | `s3eResult s3eSoundSetInt(s3eSoundProperty, int32)` | boz l.10031 | stub |
| s3eSoundGetFreeChannel | `int s3eSoundGetFreeChannel()` | boz l.10059 | stub |
| s3eSoundChannelPlay | `s3eResult s3eSoundChannelPlay(int channel, int16* start, uint32 numSamples, int32 repeat, int32 loopfrom)` | boz l.10072 | stub |
| s3eSoundChannelStop / Pause / Resume | boz l.10110, 10124, 10138 | stub |
| s3eSoundChannelGetInt / SetInt | boz l.10152, 10186 | stub (`SetInt` VOLUME/PITCH per import list) |
| s3eSoundChannelRegister / UnRegister | `s3eResult s3eSoundChannelRegister(int channel, s3eSoundChannelCallback, s3eCallback, void*)` boz l.10231, 10248 | stub |

## Callback behaviour

END_SAMPLE (`s3eSoundChannelCallback`) is fired when a channel finishes. Fab queues it and dispatches
it from the frame pump only, because callbacks run inside `Play` corrupt the engine's voice state
(SIGSEGV `0x4a0d71f8` in the comment). Community.

## Observed

- Our port never plays PCM: `s3eSoundChannelPlay` is in the game's imports (`api-inventory` line 443), so the
  first time the game plays a sound it will get the stub result 0.

## Gaps

- Channel count, output frequency and sample format used by the game (`s3eSoundGetInt` keys) not yet decoded.
