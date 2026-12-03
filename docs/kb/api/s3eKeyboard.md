# s3eKeyboard

Our HLE: `src/hle/input.cpp` (`HLE(s3eKeyboardGetState)` returns `KeyStates()[key]`; `HLE(s3eKeyboardRegister)`
stores the callback; `InputKeyboardYield` fires `Keyboard` callback 0 from `s3eDeviceYield`; `SetInt` returns 0).
Game imports (`docs/api-inventory.md` lines 139, 231, 242): `s3eKeyboardGetState`, `s3eKeyboardSetInt`,
`s3eKeyboardRegister`. Our 20 s run: one `s3eKeyboardRegister` (callback 0 = KEY_EVENT), no `s3eKeyboardUpdate`.

Confidence labels: **official** = vendor reference (Marmalade Doxygen, 2012 snapshot below); **community** = other
public code; **inferred** = our reasoning.

## Sources

- **Official** Marmalade API reference, S3E Keyboard page (Doxygen, 2012-11-30 snapshot; copyright 2012):
  `https://web.archive.org/web/20121130175002id_/http://docs.madewithmarmalade.com:80/native/api_reference/api/group__keyboardapigroup.html`
  (raw `refs/raw/marmalade-doxy-keyboardapigroup.html`). The live host does not resolve from our machine.
- **Community** boz `source/marmalade/s3e_compat.h` 228–328 (enums, struct and ABI asserts) and `s3e_compat.c`
  7837–7990: https://github.com/devnoname120/boz-vita/blob/HEAD/source/marmalade/s3e_compat.h (raw `refs/raw/boz-vita_s3e_compat.h.txt`).
- **Official** marmalade/sdl `upstream/src/video/s3e/SDL_s3eevents.c` (s3eKey -> SDL key table, uses the enum
  names in the official order): https://github.com/marmalade/sdl/blob/HEAD/upstream/src/video/s3e/SDL_s3eevents.c
  (raw `refs/raw/marmalade-sdl_SDL_s3eevents.c.txt`).
- **Community** Habr 161849 (Russian, Dec 2012, "Framework в Мармеладе (часть 2)", GlukKazan): the Android Back
  key is handled as `s3eKeyBack` and `s3eKeyAbsBSK`. https://habr.com/en/articles/161849 (read via WebFetch, 2026-12-03).
- **Community, unverified** Stack Overflow question 18174721 ("marmalade sdk app not closing on wp8"): search
  snippet only (the page refuses automated fetches from here). Claim: check `S3E_KEY_STATE_PRESSED`, not `DOWN`,
  for `s3eKeyBack`. https://stackoverflow.com/questions/18174721/marmalade-sdk-app-not-closing-on-wp8
- **Community, unreachable** Tizen developer forum thread (node/4057, "callback never fires on back button"):
  the URL now redirects to a different site and has no Wayback snapshot. Not read.

## Enums

`s3eKeyboardCallback` (official): `S3E_KEYBOARD_KEY_EVENT = 0`, `S3E_KEYBOARD_CHAR_EVENT = 1`, `CALLBACK_MAX`. Same in boz (lines 237–241).

`s3eKeyboardProperty` (official, `s3eKeyboardGetInt` / `SetInt`): `HAS_NUMPAD = 0`, `HAS_ALPHA = 1`,
`HAS_DIRECTION = 2`, `NUMPAD_ORIENTATION = 3`, `GET_CHAR = 4`. (boz adds `INPUT_TYPE = 5`, `ENABLE_APP_EXIT = 6`;
community only, not in the 2012 vendor reference.)

`s3eKeyboardNumpadOrientation` (official): `S3E_NUMPAD_ORIENT_NORMAL = 0`, `ROT90 = 1`, `ROT180 = 2`, `ROT270 = 3`.

`s3eKeyboardError` (official): `NONE 0`, `PARAM 1`, `TOO_MANY 2`, `ALREADY_REG 3`, `NOT_FOUND 4`, `UNAVAIL 5`, `DEVICE 6`.

Key-state bits (official `#define`s, boz identical):

- `S3E_KEY_STATE_DOWN` = `1 << 0` (1): key is down now.
- `S3E_KEY_STATE_PRESSED` = `1 << 1` (2): went up -> down since the last `s3eKeyboardUpdate()`.
- `S3E_KEY_STATE_RELEASED` = `1 << 2` (4): went down -> up since the last `s3eKeyboardUpdate()`.
- `S3E_KEY_INVALID` = `(s3eKey)0`. `S3E_KEYBOARD_DISP_LENGTH` = 16 (display-name buffer size).

### `s3eKey` numeric values

The 2012 Doxygen enum summary lists the **141** names (`s3eKeyFirst` .. `s3eKeyAbsBSK`) with **no `=` values**, so
each value is its position in that list (C implicit numbering, `s3eKeyFirst = 0`). Official text for each name
is in the reference (for example, `s3eKeyBack` "Back key", `s3eKeyMenu` "Menu key", `s3eKeyAbsBSK` "Abstract backwards softkey").

Selected values, **inferred from the official list order** (labelled inferred; not read from any SDK 8.6.1 header):

| name | value | name | value |
|---|---|---|---|
| s3eKeyFirst | 0 | s3eKeyRSK | 72 (right soft key) |
| s3eKeyEsc | 1 | s3eKeyLSK | 73 (left soft key) |
| s3eKeyTab | 2 | s3eKeyHash | 76 |
| s3eKeyBackspace | 3 | s3eKeyStar | 77 |
| s3eKeyEnter | 4 | s3eKeyOk | 78 (select) |
| s3eKeyLeftShift | 5 | s3eKeyCLR | 79 |
| s3eKeyLeftControl | 6 | s3eKeyVolUp / VolDown | 80 / 81 |
| s3eKeyReserved | 7 | s3eKeyCamera | 82 |
| s3eKeySpace | 8 | s3eKeyHomePage | 88 |
| s3eKeyLeft / Up / Right / Down | 9 / 10 / 11 / 12 | s3eKeyF11 / F12 | 97 / 98 |
| s3eKey0 .. s3eKey9 | 13 .. 22 | s3eKeyBack | **126** (Android Back, per Habr) |
| s3eKeyA .. s3eKeyZ | 23 .. 48 | s3eKeyMenu | **127** |
| s3eKeyF1 .. s3eKeyF10 | 49 .. 58 | s3eKeySearch | 128 |
| s3eKeyNumPad0 | 59 | s3eKeyAbsGameA | 130 |
|  |  | s3eKeyAbsUp / Down | 134 / 135 |
|  |  | s3eKeyAbsLeft / Right | 136 / 137 |
|  |  | s3eKeyAbsOk | 138 |
|  |  | s3eKeyAbsASK / AbsBSK | 139 / 140 (last entry) |

**Cross-check (community, boz `s3e_compat.h` 243–315):** boz writes explicit `= n` values. Of the 70 names both
lists share, 59 have the same value as the implicit position above, including `Back = 126`, `Menu = 127`,
`RSK = 72`, `LSK = 73`, `Ok = 78`, `Enter = 4`, `Esc = 1`, `Left = 9`, `Up = 10`. The 11 that differ are the Abs
keys (next paragraph). boz's list is shorter (71 entries; it lacks F1–F10, the NumPad keys, `Search`, `Hash`,
`Star` and most later keys), so its numbers are **not** a full table.

**Conflict (flagged):** the Abs keys do not agree. Official implicit positions are `AbsGameA = 130 .. AbsBSK = 140`;
boz writes `AbsGameA = 200 .. AbsBSK = 210`. Our `src/hle/input.cpp` (line 44) uses `kKeyAbsOk = 208`,
`kKeyAbsBSK = 210` and cites the official Doxygen for them, so it follows boz, not the 2012 reference.
The SDK 8.6.1 header may use explicit values (boz numbers look like a later header); verify against the SDK
dump or against the game's own table before changing either side. Non-Abs values (Back, Menu, RSK, LSK, Enter)
agree in both sources.

## Functions (official signatures and behaviour)

```
int32     s3eKeyboardGetState(s3eKey key)     // flags DOWN|PRESSED|RELEASED; 0 and PARAM if key invalid
s3eResult s3eKeyboardUpdate()                 // refreshes the key-state buffer from the OS
s3eKey    s3eKeyboardAnyKey()                 // 0 if none pressed; does NOT update the state buffer
void      s3eKeyboardClearState()             // resets polling state only; no effect on callbacks
s3eWChar  s3eKeyboardGetChar()                // next logical char, or S3E_WEOF if none
s3eResult s3eKeyboardGetDisplayName(char* dst, s3eKey key, s3eBool terminateString = 1)  // dst >= 16 chars
s3eResult s3eKeyboardRegister(s3eKeyboardCallback cbid, s3eCallback fn, void* userdata)
s3eResult s3eKeyboardUnRegister(s3eKeyboardCallback cbid, s3eCallback fn)
int32     s3eKeyboardGetInt(s3eKeyboardProperty)    // -1 if invalid
s3eResult s3eKeyboardSetInt(s3eKeyboardProperty, int32)   // enables char input on some platforms
s3eKeyboardError s3eKeyboardGetError(); const char* s3eKeyboardGetErrorString()
```

- `s3eKeyboardGetState` reports the state **as of the last `s3eKeyboardUpdate()`**. The PRESSED and RELEASED
  bits clear on the next update (official: "since the last call to s3eKeyboardUpdate").
- Official: `s3eKeyboardUpdate` is the poll refresh. `src/hle/input.cpp` has no `HLE(s3eKeyboardUpdate)` handler
  (grep), and the game does not call it in our 20 s run (`refs/raw/our-run-stats-20s.txt`). Whether polled bits
  change in our port therefore depends on `KeyChange` and not on `Update` (inferred; check `KeyChange` before
  relying on it).
- `s3eKeyboardRegister` errors: PARAM (callback not a valid member or fn NULL), TOO_MANY, ALREADY_REG (same cbid+fn).

## Callback structs and timing

- `S3E_KEYBOARD_KEY_EVENT` (official): "called whenever a physical key is pressed or released". systemData is an
  `s3eKeyboardEvent*`. **Fires only during `s3eDeviceYield()`** (official remark).
- `s3eKeyboardEvent` (community, boz lines 320–328, with ABI asserts): `{ uint32 m_Key; uint32 m_Pressed; }`, size 8,
  `m_Pressed` at offset 4. `m_Key` holds an `s3eKey` value. `m_Pressed` as 1 = down is inferred from the field name;
  the vendor page does not state it.
- `S3E_KEYBOARD_CHAR_EVENT` (official): "called whenever a new logical character is generated"; one event can
  follow several key presses (for example Shift + 5). systemData is an `s3eKeyboardCharEvent*` with a
  unicode `s3eWChar` (struct layout not in the vendor page; see Gaps). **Fires only during `s3eDeviceYield()`.**
- `s3eKeyboardClearState` does not affect callbacks (official).

## Android Back and Menu mapping

- **Community (Habr 161849):** the Android Back key reaches the app as `s3eKeyBack` and `s3eKeyAbsBSK`. The
  author registers both with `regKey` and handles both by quitting the current scene.
- **Our port:** `src/hle/input.cpp` maps Esc to `s3eKeyBack` and `s3eKeyAbsBSK` (line 56), following the same
  pattern as boz-vita.
- **Unverified (search snippet, Stack Overflow 18174721):** test `S3E_KEY_STATE_PRESSED` rather than `DOWN` when
  handling `s3eKeyBack`. Not read in full.
- `s3eKeyMenu` = 127 (inferred). The Menu hardware key mapping on Android is not documented in what we read.

## Our port: what the game needs

- The game registers the KEY_EVENT callback once (`refs/raw/our-run-stats-20s.txt`: one `s3eKeyboardRegister`) and
  polls `s3eKeyboardGetState` (`docs/api-inventory.md` line 139, comment "Back = Esc").
- Our HLE fills `KeyStates()` through `KeyChange` and delivers KEY_EVENT in `InputKeyboardYield`. Keep the
  values in `input.cpp` consistent with the chosen source (see the Abs conflict above).

## Gaps

- Full `s3eKey` table with confirmed numbers: needs the SDK 8.6.1 header (`s3eKeyboard.h` preprocessed dump) or
  the game's own key constants. The 2012 reference gives names and order only.
- `s3eKeyboardCharEvent` field names and layout: not in the vendor page we read; boz `s3e_compat.h` may have it
  (not checked here).
- `S3E_WEOF` value: not stated in what we read.
- Whether SDK 8.6.1 `s3eKeyboardProperty` numbering changed: boz adds INPUT_TYPE=5 and ENABLE_APP_EXIT=6, which
  the 2012 reference lacks. Unverified which version is real.
