# s3eKeyboard

Confidence: enums and structs **community** (boz `s3e_compat.h`); signatures **community** (boz `s3e_compat.c`).
Our HLE: `src/hle/input.cpp` (`s3eKeyboardGetState`, `s3eKeyboardRegister`, `s3eKeyboardSetInt`).

Sources:
- boz `source/marmalade/s3e_compat.h` 230–328 (raw `refs/raw/boz-vita_s3e_compat.h.txt`); `s3e_compat.c` 7837–7990: https://github.com/devnoname120/boz-vita/blob/HEAD/source/marmalade/s3e_compat.h
- Game usage: `refs/raw/our-run-debug-20s.txt` ("Keyboard callback 0 registered"); `refs/raw/our-run-stats-20s.txt` (`s3eKeyboardRegister` 1, no `s3eKeyboardUpdate` calls).
- Official sample: `s3eKeyboardUpdate()` after `s3ePointerUpdate()` each frame (https://github.com/marmalade/Made_With_Marmalade_in_minutes/blob/HEAD/My2DGame/src/main.cpp).

## Functions

| function | signature | source | our HLE |
|---|---|---|---|
| s3eKeyboardRegister | `s3eResult s3eKeyboardRegister(s3eKeyboardCallback, s3eCallback, void*)` | boz l.7837 | stores; **never fired** |
| s3eKeyboardUnRegister | `s3eResult s3eKeyboardUnRegister(s3eKeyboardCallback, s3eCallback)` | boz l.7841 | not wired |
| s3eKeyboardGetState | `int32 s3eKeyboardGetState(uint32 raw_key)` | boz l.7896 | returns `KeyStates()[key]` |
| s3eKeyboardUpdate | `s3eResult s3eKeyboardUpdate()` | boz l.7927 | **not wired** (stub); game does not call it in our runs |
| s3eKeyboardAnyKey | `s3eKey s3eKeyboardAnyKey()` | boz l.7911 | not wired |
| s3eKeyboardClearState | `void s3eKeyboardClearState()` | boz l.7920 | not wired |
| s3eKeyboardGetInt / SetInt | boz l.7950 / 7968 | `SetInt` returns 0 silently; GetInt not wired |
| s3eKeyboardGetDisplayName | boz l.7976 | not wired |

## Enums and structs (community, boz)

- `s3eKeyboardCallback`: `KEY_EVENT = 0`, `CHAR_EVENT = 1`, `CALLBACK_MAX = 2` (boz l.237–241).
- `s3eKeyboardEvent` (8 bytes): `{ uint32 m_Key; uint32 m_Pressed; }` (boz l.320–328).
- `s3eKey` enum: long list (boz l.243–315). Not transcribed here (see boz header).
- State bits: `S3E_KEY_STATE_DOWN = 1<<0`, `PRESSED = 1<<1`, `RELEASED = 1<<2` (boz l.317–319).
- `S3E_KEYBOARD_DISP_LENGTH = 16`.

## Callback behaviour

KEY_EVENT: delivered from the pump to the registered callback with a `s3eKeyboardEvent*` system data.
boz fires it at `s3e_compat.c:6504` and tracks state in `set_keyboard_callback_state`. Community.
Our HLE never fires it.

## Observed

- The game registers Keyboard callback 0 (KEY_EVENT) and does not call `s3eKeyboardUpdate` in our runs.

## Gaps

- The full `s3eKey` table and the exact state machine need the boz header transcribed.
