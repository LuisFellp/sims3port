# s3eAudio (music streams)

Confidence: signatures **community** (boz `s3e_compat.c` 9833–9990); imports list **ours** (`docs/api-inventory.md` rows 24–326). Our HLE: none (calls fall to the stub, logged as `[W][stub] s3eAudioSetInt(0x0, 0x0)`), so audio is **not implemented**.

Sources:
- boz `source/marmalade/s3e_compat.c` 9833–9990 (raw `refs/raw/boz-vita_s3e_compat.c.txt`): https://github.com/devnoname120/boz-vita/blob/HEAD/source/marmalade/s3e_compat.c
- fab reference audio: `refs/fab-sims3/loader/src/s3e_audio.c` (1012 lines; comments on END_SAMPLE pumping at the frame swap, lines 362–395): https://github.com/fabriciodutra649-bot/The-Sims-3-Android-port (8aa4a53)
- Our imports: `docs/api-inventory.md`. The game plays MP3 from the OBB (`audio/*.mp3`, `docs/api-inventory.md` line 53).

## Functions

| function | signature | source | our HLE |
|---|---|---|---|
| s3eAudioPlay | `s3eResult s3eAudioPlay(const char* filename, uint32 repeatCount)` | boz l.9890 | stub |
| s3eAudioPlayFromBuffer | `s3eResult s3eAudioPlayFromBuffer(void*, uint32, uint32)` | boz l.9919 | not imported by the game |
| s3eAudioStop | `void s3eAudioStop()` | boz l.9950 | stub |
| s3eAudioPause / Resume | `s3eResult s3eAudioPause()` / `s3eAudioResume()` | boz l.9965, 9974 | stub |
| s3eAudioIsPlaying | `s3eBool s3eAudioIsPlaying()` | boz l.9984 | not wired |
| s3eAudioGetInt | `int32 s3eAudioGetInt(s3eAudioProperty)` | boz l.9833 | stub returns 0 (`[W][stub] s3eAudioGetInt(0x0)`) |
| s3eAudioSetInt | `s3eResult s3eAudioSetInt(s3eAudioProperty, int32)` | boz l.9869 | stub returns 0 |
| s3eAudioRegister | `s3eResult s3eAudioRegister(s3eAudioCallback, s3eCallback, void*)` | boz l.9883 | not imported by the game in our runs |
| s3eAudioIsCodecSupported | ours import row 182 | not checked in boz |

## Enums (community, boz)

- `s3eAudioProperty`: `S3E_AUDIO_VOLUME = 0`, ... (boz `s3e_compat.h` 524–534).
- `s3eAudioCallback`: `S3E_AUDIO_STOP = ...`, `CALLBACK_MAX = 3` (boz 531–533). The boz runtime fires `S3E_AUDIO_STOP` at `s3e_compat.c:3492`.

## Observed

- Our run: `s3eAudioSetInt(0x0, 0x0)` and `s3eAudioGetInt(0x0)` are called once each through the stub.
- No `s3eAudioPlay` call appears in the 20 s stats.

## Gaps

- Audio is unimplemented in our port. The MP3 path (`s3eAudioPlay`) needs a decoder and a playback
  path; the reference uses minimp3 and SDL (`refs/fab-sims3/loader/src/s3e_audio.c`), and our `vcpkg.json` already has minimp3.
- Exact `S3E_AUDIO_*` values not transcribed (boz header lines 524–534).
