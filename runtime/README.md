# Battle City MAME runtime

The target is the English Battle City game in Nintendo Switch NAMCO MUSEUM ARCHIVES Vol 2. This runtime builds a Nintendo Entertainment System subtarget from MAME commit `ce8812e6a1dcafc97fbafc6d48b0c8184984845f`. The default build runs the playable game in `runtime/cartridge/`. Both platforms build the same iNES file. See the [game controls, reference comparison and acceptance results](cartridge/README.md).

The upstream GitHub counts checked on 2026-11-23 were 10,738 for MAME, 2,714 for cc65, 17,054 for SDL and 27,793 for Emscripten. Gradle had 18,941, Playwright had 100,823 and FFmpeg had 67,987. FFmpeg is used for the independent Switch screenshot comparison. [MAME](https://github.com/mamedev/mame) · [cc65](https://github.com/cc65/cc65) · [SDL](https://github.com/libsdl-org/SDL) · [Emscripten](https://github.com/emscripten-core/emscripten) · [Gradle](https://github.com/gradle/gradle) · [Playwright](https://github.com/microsoft/playwright) · [FFmpeg](https://github.com/FFmpeg/FFmpeg)

## Replay check

The following command exercises the separate controller and audio diagnostic on Linux with MAME 0.285 installed.

```sh
SDL_VIDEODRIVER=dummy python3 tests/nes/probe.py /tmp/controller-test.nes --mame /usr/games/mame
```

The cartridge reads both controller ports and programs the pulse channel with four distinct frequencies. The test compares each entire 256×240 frame for 120 frames after an in-process load, then repeats in a fresh emulator process using the on-disk state. After each replay, the harness restores the checkpoint again, changes the second controller input and checks that the cartridge receives the new input and displays a different picture. It checks each controller independently, measures four PCM tones and checks that the final tone follows the new second-player input. For this cartridge, restoring a checkpoint three frames before the presentation target lets MAME regenerate the video pipeline. The harness replays the neutral inputs used during those three frames.

## Target builds

Run from the repository root. Use a build path without spaces for MAME's upstream GNU Make build. Each command checks out the pinned revision into a separate platform build tree. An optional second argument names an iNES cartridge you are entitled to package. The manual **Battle City NES runtime** workflow defaults to the game and uploads the resulting APK or static files. Select `probe` in the workflow or pass `--probe` locally to run the diagnostic cartridge. Building the game requires Python 3 and the cc65 tools (`cc65`, `ca65` and `cl65`) on PATH.

```sh
bash tools/build-mame-runtime.sh web
bash tools/build-mame-runtime.sh android
```

Web requires an activated Emscripten 6.0.2 SDK, Python 3.14 for `compression.zstd`, and a native C++ build environment. Serve `build/mame-runtime/web/site/` over HTTPS or HTTP on localhost. Enter activates the canvas and browser audio. The title remains visible until the first rendered frame. Missing files retry automatically after Enter. Enter also retries them manually or reloads the page after an engine abort. Player 1 uses WASD, J and K. Player 2 uses arrows, N and M. Enter and right Shift map to Start and Select. The browser entry mounts IndexedDB-backed storage before starting the core.

The Web build links the software renderer and packages the cartridge separately. The loader checks SHA-256 digests and streams independent Zstandard blocks into the WebAssembly compiler using a decoder built from MAME's bundled sources. Deploy the entire site together. Keep `index.html` and `offline.js` revalidatable. Files under `core/` have content hashes and can be cached indefinitely. With Cache Storage and service workers available, a refresh reuses completed files and the last complete release can open offline. Other wallpapers load on selection. Run `node tests/nes/browser-download.cjs build/mame-runtime/web/site` with the Web Playwright dependencies installed to exercise these paths.

The browser scales the 320×240 game canvas to the viewport. The system menu renders at the physical pixel size of its visible 16:9 area and follows window resizing while open. On a Windows machine with Edge and the project’s Playwright dependency installed, run `node tests/nes/browser-clock.cjs http://127.0.0.1:8765/ msedge` against the served game. Keep the test window in the foreground to measure frame delivery and audio continuity.

Android TV requires JDK 17, Gradle 9.9.3, Android Gradle Plugin 9.5.3, SDK Platform 34, Build Tools 36.0.0, NDK r28c and SDL 3.4.12. Set `ANDROID_NDK_HOME` to the NDK and `SDL_INSTALL_ROOT` to a directory with the official AAR's headers, ARMv7 shared library and a matching `sdl3.pc`. The [build workflow](../.github/workflows/mame-runtime.yml) shows how to extract them. Gradle writes the APK to `runtime/android/build/outputs/apk/debug/BattleCity-debug.apk`.

## Acceptance

The native gameplay harness tests all 35 stage boundaries. The Web gameplay harness drives the release keyboard mappings through both controller ports. See the [acceptance record](cartridge/README.md) for the procedures and the limits of Switch and TV validation.


## Shared player menu

Esc on a keyboard or the left shoulder button on a gamepad opens the shared System Menu. Save and Load show four horizontal slots with the date and a screenshot of each saved game. Left and right select a slot. Delete on a keyboard or the west face button on a gamepad toggles overwrite protection for an occupied slot. Settings stores the screen size, anti-aliasing, scan lines and wallpaper. Screen Settings shows the same fixed shooter scene in all four modes. The regular-weight menu face is a bitmap subset generated from the pinned MAME documentation font. Its SIL license is included in both packages. Saving, resetting and returning to the Battle City title require confirmation. Backspace or the east face button returns to the preceding page. Staff Credits scrolls the original English collection credits, with Down for fast scrolling. R on the keyboard and the right shoulder button on a controller rewind directly. The core records a checkpoint every emulated second. The interval is a property of this build.

Controller Settings shows the two keyboard ports on Web and assigned, connected players on TV. A complete gamepad or a pair of Joy-Con controllers can join a free TV port by holding L and R together. Neither shoulder reaches the game until both are released. Bluetooth pairing stays in Android settings. After a focus loss, release the controls and press Enter or P1 Start. After a disconnect, use the reconnected player’s Start button.

Save slots live under a directory named for the SHA-256 digest of the cartridge. Each slot is written to a temporary file before replacement. The browser serializes IndexedDB writes and flushes again when saves overlap. Storage errors go to the console. Hold and save operations do not draw overlays. Browser keyboard startup, changing NES pixels, independent controller tones, rewind and persistent save/load can be checked with the existing Web Playwright dependencies:

```sh
node tests/nes/browser.cjs http://127.0.0.1:8765/
```

## Diagnostic build results, 2026-11-21

| Artifact | SHA-256 |
| --- | --- |
| Web package built with `--probe` | `271510104a43ff9711f83ef45aded78369f268a3890106d3ceaec1c4de271734` |
| APK built with `--probe` | `583cb3d7b2e58ae771c4586b5f0ea8a9d8c41b72448cd975a4807af0977a890a` |
| Diagnostic cartridge | `bdb37899de7faaf640c43c46aff0a50a6173afa3348947d8a94b9a874bedc36a` |

Serve the extracted site or the build output and open its local address:

```sh
python3 -m http.server 8000 --bind 127.0.0.1 --directory build/mame-runtime/web/site
```

Chromium 153.0.8010.12 and WebKit 26.6 on Linux passed keyboard startup, changing NES pixels, four PCM pitches selected independently by the two players, menu rewind followed by new input, save, refresh and load. The browser test measures PCM at the Web Audio backend input and checks the audio context is running.

The 120-frame trace has SHA-256 `4c3f9d1aadba3e6c1501fa1c5063064360365a47d944936f40388639f90a83bd` on both the Linux MAME 0.285 reference and the pinned WebAssembly core. Chromium verified in-process and fresh-page restores against that trace. To repeat the trace test on the built site:

```sh
node tests/nes/browser-replay.cjs http://127.0.0.1:8000/
```

In a disposable Chromium profile, a simulated IndexedDB flush failure preserved the previous committed slot byte-for-byte after restart. An invalid in-memory slot header did not report a successful load, and the intact persistent slot loaded on restart.

## Playable Android TV build

The Actions artifacts are `game-tv-armeabi-v7a` (install `tv-armeabi-v7a.apk`) and `game-web` (extract and serve `BattleCity-Web.zip`). The TV app uses SDL software rendering. Standard gameplay uses a 256×240 SurfaceView buffer. The System Menu and picture filters use the layout resolution.

Both NES controller ports are available at startup. Gamepads can connect before or during play. The first controller used takes player 1, and the next takes player 2. A Switch Pro Controller controls one player. A left and right Joy-Con together control one player and keep their player number when one half reconnects. Use the printed + for Start, − for Select, L for the system menu, and R for rewind. In the system menu the printed A confirms and B goes back. In stage selection A advances and B goes back one stage.

To trace a physical TV, enable the input log before launching the game. Press +, − and L once and capture the Android key, scan code, normalized button and SDL registration. Setting the tag back to WARN and relaunching ends tracing.

```sh
adb shell setprop log.tag.BattleCityPad DEBUG
adb shell am force-stop org.jiangc.bc
adb shell am start -n org.jiangc.bc/.GameActivity
adb logcat -d -s ControllerInput:D BattleCityPad:D MAME:V
adb shell setprop log.tag.BattleCityPad WARN
```

## Android TV acceptance

On a Linux host with KVM and the Android SDK, run the following command on a clean emulator. The Android TV 14 x86 system image translates ARM instructions and runs the same ARMv7 APK that users download. The harness verifies its installed ABI and SHA-256 for each suite. It exercises two independent controllers, Switch Pro and paired Joy-Con, save/load, rewind, three game and audio clock windows, five endings, and 720p and 1080p menu captures.

```sh
bash tests/nes/television-avd.sh tv-armeabi-v7a.apk game.lbl build/tv-result
```

For frame pacing on a dedicated ARMv7 TV connected through ADB, run `python3 tests/nes/tv_fluency.py tv-armeabi-v7a.apk game.lbl build/tv-fluency`. The same suite runs on the Android TV 14 CI emulator after controller and menu tests, using the installed delivery APK. Three consecutive windows per scene measure opening music, normal play and explosions. The HTML report and `tv-fluency.csv` in the measurements ZIP record game/PCM speed, presentation intervals and per-track underruns. N/A means track counts could not be established at both boundaries. Host ABI and emulator status identify where the samples were taken.
