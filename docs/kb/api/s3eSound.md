# s3eSound (PCM channels)

Our HLE: **not implemented** (stubs). Imports used by the game (`docs/api-inventory.md` lines 440–445):
`s3eSoundGetInt`, `s3eSoundGetFreeChannel`, `s3eSoundChannelSetInt`, `s3eSoundChannelPlay`,
`s3eSoundChannelStop`, `s3eSoundChannelUnRegister`. Our own runs do not record a PCM play yet.

Confidence labels: **official** = vendor reference (Marmalade Doxygen, 2013 snapshot below) or SDK code in
the `marmalade` org; **community** = other public code; **inferred** = our reasoning. The vendor enum
summaries print explicit `= n` values for every enumerator on this page, and boz's header gives the same
numbers (checked name by name).

## Sources

- **Official** Marmalade API reference, S3E Sound page (Doxygen, 2013-09-01 snapshot):
  `https://web.archive.org/web/20130901051618id_/http://docs.madewithmarmalade.com:80/native/api_reference/api/group__soundapigroup.html`
  (raw copy `refs/raw/marmalade-doxy-soundapigroup.html`, gitignored). The live host
  `docs.madewithmarmalade.com` does not resolve from our machine, so the archive is the only route.
- **Official** SDK code, marmalade/sdl `upstream/src/audio/s3e/SDL_s3eaudio.c` (channel 0 generate-audio
  callback, `s3eSoundGetInt(S3E_SOUND_OUTPUT_FREQ)`): https://github.com/marmalade/sdl/blob/HEAD/upstream/src/audio/s3e/SDL_s3eaudio.c
  (raw `refs/raw/marmalade-sdl_SDL_s3eaudio.c.txt`).
- **Community** boz `source/marmalade/s3e_compat.h` (enum and struct layout, lines 536–580) and
  `s3e_compat.c` 9991–10280: https://github.com/devnoname120/boz-vita/blob/HEAD/source/marmalade/s3e_compat.h
  (raw `refs/raw/boz-vita_s3e_compat.h.txt`).
- **Community, measured in reference**: fab `refs/fab-sims3/loader/src/s3e_audio.c` 362–395, END_SAMPLE
  is queued and dispatched from the frame pump, not from inside `s3eSoundChannelPlay` (comment cites a
  SIGSEGV). https://github.com/fabriciodutra649-bot/The-Sims-3-Android-port (8aa4a53).

## Defines (official)

- `S3E_SOUND_MAX_FREQ` = `0x40000`. Maximum frequency for any frequency reference.
- `S3E_SOUND_MAX_VOLUME` = `0x100`. Maximum volume for any volume reference (.8 fixed point).

## Enums (official values unless marked)

`s3eSoundProperty` (used by `s3eSoundGetInt` / `s3eSoundSetInt`):

| name | value | access | meaning (official text) |
|---|---|---|---|
| S3E_SOUND_VOLUME | 0 | r/w | Master volume, .8 fixed point, 0x100 = max. Starts equal to VOLUME_DEFAULT. |
| S3E_SOUND_OUTPUT_FREQ | 1 | r | Frequency the output device runs at. Matters only for GEN_AUDIO callbacks. Set at deploy with ICF `[s3e] SoundOutputFreq`. |
| S3E_SOUND_DEFAULT_FREQ | 2 | r/w | Default channel frequency, Hz. Defaults to **11000**. |
| S3E_SOUND_NUM_CHANNELS | 3 | r | Number of software channels. (Count not stated in the reference.) |
| S3E_SOUND_USED_CHANNELS | 4 | r | 32-bit mask, bit n = 0 means channel n is free. |
| S3E_SOUND_AVAILABLE | 5 | r | 1 if the sound device is available. |
| S3E_SOUND_VOLUME_DEFAULT | 6 | r | Default volume, device-dependent, .8 fixed point. |
| S3E_SOUND_STEREO_ENABLED | 7 | r | 1 if the device is in stereo mode (ICF `[S3E] StereoSound`). |

`s3eSoundChannelProperty` (used by `s3eSoundChannelGetInt` / `s3eSoundChannelSetInt`):

| name | value | access | meaning (official text) |
|---|---|---|---|
| S3E_CHANNEL_PITCH | 0 | r/w | Pitch as channel frequency / default frequency, .16 fixed point. `0x10000` = normal, `0x20000` = +1 octave, `0x8000` = -1 octave. Sets rate to `PITCH * DEFAULT_FREQ / 0x10000`. Capped at MAX_FREQ. |
| S3E_CHANNEL_RATE | 1 | r/w | Channel frequency in Hz. Defaults to DEFAULT_FREQ (11000). Capped at `S3E_SOUND_MAX_FREQ`. No effect on GEN_AUDIO channels. |
| S3E_CHANNEL_USERVAR | 2 | r/w | Free user variable, not used by the system. |
| S3E_CHANNEL_VOLUME | 3 | r/w | Channel volume, .8 fixed point, 0x100 = max (clamped). No effect on GEN_AUDIO channels. |
| S3E_CHANNEL_STATUS | 4 | r | 1 if playing, else 0. |
| S3E_CHANNEL_PAUSED | 5 | r | 1 if paused, else 0. |

`s3eSoundChannelCallback`:

| name | value | when it fires (official text) |
|---|---|---|
| S3E_CHANNEL_END_SAMPLE | 0 | A sample finished playing. Return non-zero to play it again. |
| S3E_CHANNEL_GEN_AUDIO | 1 | Output needs new mono samples. Return the count of 16-bit samples written to `m_Target`. |
| S3E_CHANNEL_STOP_AUDIO | 2 | The channel was stopped. No return value. |
| S3E_CHANNEL_GEN_AUDIO_STEREO | 3 | As GEN_AUDIO, but `m_NumSamples` counts 32-bit L/R pairs and the return value is pairs. |

`s3eSoundError` (`s3eSoundGetError`): NONE 0, PARAM 1, TOO_MANY 2, ALREADY_REG 3, NOT_FOUND 4 (no free
channel, or callback not found), UNAVAIL 5. Official. `s3eSoundGetError` clears the error on read.

Structs (community, boz `s3e_compat.h`; the official page lists the names only):

- `s3eSoundEndSampleInfo { int32 m_Channel; int32 m_RepsRemaining; int16* m_NewData; uint32 m_NumSamples; }`
  Passed to END_SAMPLE and STOP_AUDIO. Changing fields in END_SAMPLE changes the next play (official).
- `s3eSoundGenAudioInfo { int32 m_Channel; int16* m_Target; uint32 m_NumSamples; int32 m_Mix; int16* m_OrigStart; uintptr_t m_OrigNumSamples; uint32 m_OrigRepeat; s3eBool m_EndSample; s3eBool m_Stereo; }`
  Set `m_EndSample = S3E_TRUE` to stop generating; the repeat count is decremented, END_SAMPLE fires,
  and playback resumes if repeats remain (official remark).

## Functions (official signatures)

```
int32     s3eSoundGetInt(s3eSoundProperty property)                 // -1 on invalid property, error PARAM
s3eResult s3eSoundSetInt(s3eSoundProperty property, int32 value)
int       s3eSoundGetFreeChannel()        // first channel not playing and not paused; -1 if none (error NOT_FOUND)
s3eResult s3eSoundChannelPlay(int channel, int16* start, uint32 numSamples, int32 repeat, int32 loopfrom)
s3eResult s3eSoundChannelStop(int channel)     // no error if already stopped
s3eResult s3eSoundChannelPause(int channel)    // no error if already paused
s3eResult s3eSoundChannelResume(int channel)
void      s3eSoundStopAllChannels() / s3eSoundPauseAllChannels() / s3eSoundResumeAllChannels()
int32     s3eSoundChannelGetInt(int channel, s3eSoundChannelProperty property)  // -1 on error
s3eResult s3eSoundChannelSetInt(int channel, s3eSoundChannelProperty property, int32 value)
s3eResult s3eSoundChannelRegister(int channel, s3eSoundChannelCallback cbid, s3eCallback func, void* userData)
s3eResult s3eSoundChannelUnRegister(int channel, s3eSoundChannelCallback cbid)
s3eSoundError s3eSoundGetError(); const char* s3eSoundGetErrorString()   // string only in debug builds
```

Behaviour of `s3eSoundChannelPlay` (official):

- `start` points to 16-bit samples; `numSamples` counts 16-bit samples (not bytes).
- `repeat`: **0 = play forever, 1 = play once, >1 = play that many times.**
- `loopfrom` is the sample index where repeats start.
- Errors: PARAM if channel invalid, start NULL, or numSamples 0.
- Playing a channel that is already playing replaces its data **without** END_SAMPLE or STOP_AUDIO.
- "The first call to s3eSoundChannelPlay is when the sound device is initialised. An additional thread may
  be created at this time." (official; relevant to threading, see Gaps).

Status changes (play, stop, pause, resume) are **asynchronous**: the new state may appear tens of
milliseconds later, and possibly only after an `s3eDeviceYield()` call (official note). Property changes
(`ChannelSetInt`) are synchronous (official).

Output format (official, `s3eSound` detailed description): **16-bit signed PCM**. Mono: one 16-bit sample
per frame. Stereo: interleaved L, R, 16 bits each.

## Callback timing and threading (official)

- Channel callbacks "usually called by system-level sound devices, which may be in a separate thread". So no
  S3E API call from inside a callback, **except** `s3eSoundChannelGetInt` and `s3eSoundGetInt`.
- Sound channel callbacks **do not** make `s3eDeviceYieldUntilEvent` return (official).
- GEN_AUDIO unregistration is asynchronous: the callback can still run after `UnRegister` returns. Free
  data in STOP_AUDIO instead (official).
- `s3eSoundChannelUnRegister` is asynchronous (message to the channel), so order is not guaranteed
  (official).
- Community, measured in fab reference: callbacks run from the frame pump, never inside `Play`
  (`refs/fab-sims3/loader/src/s3e_audio.c` 362–395). Our port is single-threaded; this is the model we would
  copy.

## Our port (for Phase 5)

- Game imports and what they pass (from `docs/api-inventory.md`): `s3eSoundChannelPlay(ch, int16* samples,
  nsamples, repeat, loopfrom)`, `s3eSoundChannelSetInt(ch, prop, value)` (inventory comment says
  VOLUME/PITCH; see below), `s3eSoundGetInt`, `s3eSoundGetFreeChannel`, `s3eSoundChannelStop`,
  `s3eSoundChannelUnRegister`.
- Per the coordinator's note (not re-checked in our logs): the game calls `s3eSoundChannelSetInt(ch, 1, 0x2b11)`.
  Official property 1 is `S3E_CHANNEL_RATE`, and 0x2b11 = 11025 Hz, so the game sets the channel rate to
  11025 Hz, not volume/pitch. **Our inventory comment (`VOLUME/PITCH`) is wrong for prop 1.**
- Our port has no PCM path. The minimal correct behaviour: `GetFreeChannel` returns a free index or -1;
  `ChannelPlay` stores the buffer and mixes it at the channel rate; END_SAMPLE fires when repeats are used up,
  dispatched from the frame pump.

## Gaps

- Exact `S3E_SOUND_NUM_CHANNELS` value and the game's channel count: not in the reference, and not in our logs.
- Whether the SDK 8.6.1 header adds or renumbers `s3eSoundProperty` / `s3eSoundChannelProperty`: the
  2013 snapshot is the newest vendor reference we found. Verify against `libs3e_android.so` or an SDK dump.
- Our run never logs `s3eSoundChannelPlay` arguments; to confirm the rate and repeat values, log them on the
  first call.
- Threading: the reference says "an additional thread may be created" at device init. Not verified in the
  game (our stats show no thread creation for this path).
