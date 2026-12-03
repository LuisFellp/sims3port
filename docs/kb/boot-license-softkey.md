# Boot: licence screen and softkey asset

Scope: what the game may wait for at boot (licence check), what "success" means to it, and the
`softkey` asset. Status: **partly determined**. The strings and the manifest permission are measured; the
code path that shows the licence screen has not been traced, and our 20 s runs never reach it.

Confidence labels: **official** = Google's licensing reference or a file from the game's APK (measured);
**community** = other public code or write-ups; **inferred** = our reasoning.

## 1. Evidence from the APK (measured, not committed)

Game files are under `apk/` (gitignored; extracted from `sims3.apk`, see `NOTES.md` hashes).

- **`apk/AndroidManifest.xml`** (binary XML, read as UTF-16 strings): contains `com.android.vending.CHECK_LICENSE`,
  `com.android.vending`, `INTERNET`, `ACCESS_NETWORK_STATE`. So the APK **requests the Google Play licence-check
  permission**. This is measured (official, the game's own manifest). It does not prove the code runs the check.
- **`apk/assets/licenseserver/*.txt`**: 13 locale files (`de, en, es, es_co, fr, it, ja, ko, pl, pt_BR, ru, zh_CN,
  zh_TW`), 92–264 bytes each. Each has 4 lines in most locales (5 for ru and zh_CN, 6 for zh_TW by `wc -l`; not
  analysed). In English the four lines are, in order: an OK button label; a "this application is not authorised
  for use on your Android device" message; "please wait"; "checking license". (Paraphrased; the strings are game
  assets.) **Inferred**: the screen shows "checking license / please wait" while a check is pending, and the
  "not authorised" text with OK when the check denies access.

## 2. Licence check: what success looks like (official Google LVL reference)

If the game uses Google's License Verification Library (LVL), which the manifest permission suggests, the
result codes are (official, `https://developer.android.com/google/play/licensing/licensing-reference`, read
2026-12-03):

| response | value | allow access? |
|---|---|---|
| `LICENSED` | 0 | yes (per policy) |
| `NOT_LICENSED` | 1 | no |
| `LICENSED_OLD_KEY` | 2 | optional |
| `ERROR_SERVER_FAILURE` | 4 | retry per policy |
| `ERROR_NOT_MARKET_MANAGED` | 3 | no retry (dev error or not published) |
| `ERROR_CONTACTING_SERVER` | 257 | retry per policy |
| `ERROR_INVALID_PACKAGE_NAME` | 258 | no retry |
| `ERROR_NON_MATCHING_UID` | 259 | no retry |

LVL runs the check through the Google Play client over IPC (`ILicensingService`), and the app needs
`com.android.vending.CHECK_LICENSE` (official, same page). **Inferred**: "success" for the game is the
`LICENSED` answer (0), which the game would show as "not authorised" for 1. Nothing in our port talks to
Google Play, so a real LVL call cannot succeed on Windows; the port has to either answer `LICENSED` or
never start the check.

Marmalade-specific licence docs: none found. The archived Marmalade site has no licence page under
`madewithmarmalade.com/*licen*` (Wayback CDX, 2026-12-03). The Marmalade *developer tool* licence (hub,
`iwlicense`, `s3e_plink`) is a different thing and is documented in `refs/Marmalade-Modding/docs/Cracking.md`
(community). It does not describe the runtime check in the game.

## 3. Our runs: the check does not start

- No `licenseserver/*` file is opened in our 20 s debug run (`docs/kb/blocker-splash.md` section 1.4).
- The only extension refusals in our log are `s3eAndroidJNI` and `s3eVFS` (`blocker-splash.md` 1.3).
- Our inventory plan is to return failure for EDK extension hashes (licence EA, ads, billing;
  `docs/api-inventory.md` line 133). That is our choice, not a measured game requirement.
- The XE3U image (`build/sims3_image.bin`) contains **no** string with `licens` and no `CHECK_LICENSE`, so the
  licence UI text is not in the code image; it is read from the APK assets at runtime (inferred).

So the licence screen is either shown later than our 20 s window, or it is gated by an earlier condition we
never reach. **Not determined.**

## 4. Next experiments (not done)

1. Log every `s3eFileOpen` path and every `s3eExtGetHash` hash for 60 s (not 20 s). Look for `licenseserver/`
   and for an EDK hash after the splash.
2. In the reference (fab, `refs/fab-sims3/loader/src/s3e_runtime.c`), check how `s3eExtGetHash` answers EDK
   hashes, and whether a licence file is ever read. (Not read in depth for this note.)
3. Watch for the licence text being read from the APK assets: the strings are not in the XE3U image, so
   the path must come through the file API (`s3eFileOpen` on `licenseserver/...`), which the run above would show.

## 5. Softkey asset

- **`apk/assets/softkey`** and **`apk/res/raw/softkey`**: identical (md5 `7dfa4c939ea3d73277688ea22c0fd4b9`),
  PNG 667x50, 8-bit RGBA, interlaced. Viewed: a **plain blue gradient strip with no text** (measured).
- Sibling files in `apk/res/raw/`: `softkeypressed`, `softkeysmall`, `softkeypressedsmall` (measured file names only).
  The `res/` folder is Android resources, so the soft-key bar is most likely drawn by the Android side, not by
  the s3e runtime (**inferred**).
- Fab's reference notes that the game imports `s3eKeyboard` and that its payload carries `assets/softkey`
  (`refs/fab-sims3/loader/src/s3e_input.c` ~line 848, a comment about a key-injection channel). Not a
  description of how the image is drawn.
- What the game does with the image is **not traced** in our runs. Our port does not need to draw it for the
  splash path (inferred from the above).

## 6. Summary for the port

- Do not block the boot on a licence check; no licence file is read in our runs (measured).
- If the game later shows the licence screen, the answer it expects is LVL `LICENSED` (0). Use the codes in
  section 2 when wiring any answer; don't invent other values (unverified).
- The softkey PNG is a background bar. Only draw it if the game asks for it.

## Sources

- Google LVL reference: https://developer.android.com/google/play/licensing/licensing-reference
- Game APK (local, gitignored): `apk/AndroidManifest.xml`, `apk/assets/licenseserver/*.txt`, `apk/assets/softkey`,
  `apk/res/raw/softkey*`. APK and asset hashes are in `NOTES.md` (the softkey files are not listed there).
- Our run logs: `refs/raw/our-run-debug-20s.txt`, `refs/raw/our-run-stats-20s.txt`; `docs/kb/blocker-splash.md`.
- Community: `refs/Marmalade-Modding/docs/Cracking.md` (developer tool licence, not runtime).
- Community: `refs/fab-sims3/loader/src/s3e_input.c` (comment near line 848).
- Search leads (not read): Packt "The s3eSound API" book page and cocos2d-x forum (raw PCM note) were search snippets only.
