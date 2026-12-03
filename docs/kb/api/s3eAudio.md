# s3eAudio (streamed music, MP3 from the OBB)

Our HLE: **stubs** (`src/hle/` has no audio module; calls fall to the stub, logged as `[W][stub] ...`).
Game imports (`docs/api-inventory.md` lines 53–59, 182, 326): `s3eAudioPlay` (MP3 from `audio/*.mp3` in the OBB),
`s3eAudioSetInt`, `s3eAudioGetInt`, `s3eAudioPause`, `s3eAudioResume`, `s3eAudioStop`,
`s3eAudioIsCodecSupported`. Our 20 s stats show no `s3eAudioPlay` call, so music is not reached yet.

Confidence labels: **official** = vendor reference (Marmalade Doxygen, 2013 snapshot below); **community** =
other public code; **inferred** = our reasoning.

## Sources

- **Official** Marmalade API reference, S3E Audio page (Doxygen, 2013-05-09 snapshot):
  `https://web.archive.org/web/20130509234244id_/http://docs.madewithmarmalade.com:80/native/api_reference/api/group__audioapigroup.html`
  (raw `refs/raw/marmalade-doxy-audioapigroup.html`). The live host does not resolve from our machine.
- **Official** overview index (2011, JS shell; lists the module sections only):
  `https://web.archive.org/web/20111001165904id_/http://www.madewithmarmalade.com:80/devnet/docs?url=/api/s3eapidocumentation.html`
  (raw `refs/raw/marmalade-archive-s3eindex.html`).
- **Official** SDK code, marmalade/sdl (PCM, not MP3): https://github.com/marmalade/sdl/blob/HEAD/upstream/src/audio/s3e/SDL_s3eaudio.c
- **Community** boz `source/marmalade/s3e_compat.h` 524–534 and `s3e_compat.c` 9833–10000:
  https://github.com/devnoname120/boz-vita/blob/HEAD/source/marmalade/s3e_compat.h (values agree with the official ones below).

## Defines (official)

- `S3E_AUDIO_MAX_VOLUME` = `0x100` (volume range is **0 .. 0x100**; minimum 0).

## Enums (official; explicit values in the reference)

`s3eAudioCodec` (`s3eAudioIsCodecSupported`): MIDI 1, **MP3 2**, AAC 3, AACPLUS 4, QCP 5, PCM 6, SPF 7, AMR 8,
MP4 9 (MP4/M4A with AAC audio). The game passing `2` asks about **MP3**, which matches the official value.

`s3eAudioProperty` (`s3eAudioGetInt` / `s3eAudioSetInt`):

| name | value | access | meaning (official text) |
|---|---|---|---|
| S3E_AUDIO_VOLUME | 0 | r/w | Device volume, .8 fixed point, 0 .. 0x100. Applies only to the audio device; settable before or during play. |
| S3E_AUDIO_STATUS | 1 | r | Returns one of `s3eAudioStatus`. |
| S3E_AUDIO_POSITION | 2 | r | Current position in **milliseconds**; 0 when nothing plays. |
| S3E_AUDIO_VOLUME_DEFAULT | 3 | r | Startup volume (device-dependent, .8 fixed point). |
| S3E_AUDIO_CHANNEL | 4 | r/w | Audio channel number, default 0; cannot exceed NUM_CHANNELS. |
| S3E_AUDIO_NUM_CHANNELS | 5 | r | Number of audio channels (1 on most platforms). |
| S3E_AUDIO_AVAILABLE | 6 | r | Audio device available. |
| S3E_AUDIO_MUTES_S3ESOUND | 7 | r | 1 if s3eSound output is muted while s3eAudio plays. |
| S3E_AUDIO_DURATION | 8 | r | Track length in **milliseconds**; 0 when nothing plays. |
| S3E_AUDIO_PLAYBACK_FROM_HTTP_AVAILABLE | 9 | r | 1 if play from HTTP is possible on this platform. |

`s3eAudioStatus` (values of `S3E_AUDIO_STATUS`): **STOPPED 0**, **PLAYING 1**, **PAUSED 2**, **FAILED 3**.
Official: STOPPED is the initial state; a `Play` that fails before playback starts leaves STATUS at
STOPPED, and FAILED only follows a play that began.

`s3eAudioCallback`: **S3E_AUDIO_STOP = 2**, `S3E_AUDIO_CALLBACK_MAX` (official; boz agrees: STOP = 2, MAX = 3).

`s3eAudioError` (`s3eAudioGetError`): NONE 0, PARAM 1, TOO_MANY 2, ALREADY_REG 3, NOT_FOUND 4 (file not found,
or callback not found), UNAVAIL 5, DEVICE 6, UNSUPPORTED 7, MEM 8, INVALID_DRIVE 10, INVALID_PATH 11,
**FILEFORMAT 1000**, **WRONG_STATE 1001**. Official. `s3eAudioGetError` clears the error on read.

Struct (community, boz): `s3eAudioCallbackData { uint32 m_ChannelID; }`, passed to the STOP callback.

## Functions (official signatures and behaviour)

```
s3eResult s3eAudioPlay(const char* filename, uint32 repeatCount = 1)
s3eResult s3eAudioPlayFromBuffer(void* buffer, uint32 bufferLen, uint32 repeatCount = 0)
s3eResult s3eAudioPause()          // error WRONG_STATE if not playing
s3eResult s3eAudioResume()         // error WRONG_STATE if not paused
void      s3eAudioStop()
s3eBool   s3eAudioIsPlaying()      // == (GetInt(STATUS) == PLAYING)
int32     s3eAudioGetInt(s3eAudioProperty)    // -1 and error PARAM on invalid property
s3eResult s3eAudioSetInt(s3eAudioProperty, int32)
s3eBool   s3eAudioIsCodecSupported(s3eAudioCodec)   // true means "some files of this codec", not all variants
s3eResult s3eAudioRegister(s3eAudioCallback, s3eCallback, void* userData)
s3eResult s3eAudioUnRegister(s3eAudioCallback, s3eCallback)
```

- `repeatCount` for **`s3eAudioPlay`**: 0 = play forever, **1 = play once (default)**, >1 = that many times.
- `repeatCount` for **`s3eAudioPlayFromBuffer`**: default **0 = forever**. The defaults differ between the two calls.
- **Any** `s3eAudioPlay`, `PlayFromBuffer`, `s3eVideoPlay` call stops the current track, including a paused one (official, Pause remarks).
- Pause: the s3eSound output stays silent while paused (official).

## Callback timing (official)

`S3E_AUDIO_STOP` "is called whenever audio playing stops":

- **Not** called between repetitions of one track.
- Called if playback starts and later fails.
- **Called from inside `s3eAudioStop()`** (re-entrant; a handler must not assume the stop has finished).
- May be called from inside `s3eVideoPlay()` when video overrides audio.
- May be called from `s3eDeviceYield()` if external events or data corruption stop playback.

Registration uses `s3eAudioRegister(S3E_AUDIO_STOP, fn, userdata)`. The game's import table has **no**
`s3eAudioRegister` (`docs/api-inventory.md`, grep for `s3eAudioRegister` returns nothing), so STOP callbacks
are not needed for the boot path.

## Platform notes (official)

- iOS: hardware codec only on channel 0; other channels decode in software.
- Windows: no standalone AAC; LC-AAC inside MP4 only with a splitter installed.
- Bada, BlackBerry 10, PlayBook: 1 channel; no DURATION or POSITION set.

## Our port (Phase 5)

- Plan for MP3: play from the file system (`s3eAudioPlay`), reporting STATUS = PLAYING until the file ends,
  then STOPPED. STOP may fire re-entrantly from `s3eAudioStop` (official), so the port should defer the STOP
  dispatch to the frame pump. `vcpkg.json` already lists `minimp3` (line 8), a usable MP3 decoder.
- `s3eAudioIsCodecSupported(2)` should return true, since the game asks for MP3 and the OBB holds
  `audio/*.mp3`.
- `s3eAudioGetInt(VOLUME)` should return the .8 fixed-point value (default `0x100` is the usual max; the
  official default is device-dependent, so we pick one and log it).

## Gaps

- The official reference does not give the default value of `S3E_AUDIO_VOLUME_DEFAULT`, nor whether the
  game reads it.
- The game's exact `s3eAudioPlay` repeat argument and file names are not in our logs (`audio/*.mp3` from
  `docs/api-inventory.md` line 53 only).
- The official 2013 Audio page does not cover SDK 8.6.1 changes; verify the enums against the SDK header or
  `libs3e_android.so` before shipping.
