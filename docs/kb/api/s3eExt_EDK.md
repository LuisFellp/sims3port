# s3eExt and EDK extensions

Confidence: the `s3eExtGetHash` contract **community** (our code, reference port, boz); the EDK callback enum **official** (SDK dump); the extension hash values are **measured** by us (game log).

Sources:
- SDK dump, EDK enum `s3eEdkCallback` (dump l.2016+): https://github.com/marmalade/s3eGooglePlayGames/blob/HEAD/build_s3egoogleplaygames_android_linux_scons_arm/s3eGooglePlayGames_register.ii — raw `refs/raw/marmalade-SDK-s3eGooglePlayGames_register.ii.txt`.
- boz `s3e_compat.c` 10323 (`s3eExtGetHash`): https://github.com/devnoname120/boz-vita/blob/HEAD/source/marmalade/s3e_compat.c
- Ours: `src/hle/debug_ext.cpp` (`s3eExtGetHash` returns `S3E_RESULT_ERROR` unless `ExtProvide` matches); `src/hle/ext_thread.cpp`.
- Other repos' extension `.ii` dumps with the same `s3eEdkCallback` enum: `unitpoint/monsterhome` `extensions/AdmobAds/build_admobads_android_linux_scons_arm/AdmobAds_register.ii` (community repo, not the marmalade org).

## s3eExtGetHash

`s3eResult s3eExtGetHash(uint32 hash, void* functions, uint32 functionsLen)` (boz l.10323).
The game asks for an extension by hash and passes a table; the runtime fills it. Our HLE is the only place
that answers, and it answers `S3E_RESULT_ERROR` for everything except what `ExtProvide` supplies.

## Hashes seen in our run

| hash | size | our answer | notes |
|---|---|---|---|
| 0xcc0b4a28 | 80 | provided (s3eThread, 20 slots) | `ext_thread.cpp`; slot map in `s3eThread.md` |
| 0xa3eccaf2 | 4 | unavailable | game then asserts `ASSERT (2): error loading extension: s3eAndroidJNI` (`refs/raw/our-run-debug-20s.txt`) |
| 0x17f48c9f | 16 | unavailable | game asserts `error loading extension: s3eVFS` |

Mapping hash → extension name is not known from an official source. The `s3eAndroidJNI` / `s3eVFS`
names in the assert text match the two refused hashes by position in the log (inferred).

## EDK

- `s3eEdkCallback` enum exists at dump line 2016. Values not transcribed here.
- The EA licence server, ads and billing extensions are not provided by our HLE (`debug_ext.cpp` comment).
  The game falls back. In our run no `licenseserver/*` file is opened, so the licence path does not start
  (`blocker-splash.md`).

## Gaps

- Full mapping of hashes to extension names: not determined.
- Whether the game refuses to start without `s3eAndroidJNI`/`s3eVFS`: not tested.
