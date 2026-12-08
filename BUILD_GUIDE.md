# Build guide

The mod is this repository plus prebuilt static FFmpeg/x264 libraries per platform (`third_party/ffmpeg/<platform>/`, made by `scripts/build-ffmpeg.sh`, not in git). `cmake/ffmpeg.cmake` reads the `link-libs.txt` FFmpeg writes itself, so the library list is never edited by hand.

**Vietnamese: [BUILD_GUIDE.vi.md](BUILD_GUIDE.vi.md)**

## A. GitHub Actions (recommended)
1. Create a GitHub repository and push this folder (keep `.github/workflows/build.yml`).
2. Open **Actions**; the workflow runs on every push or with *Run workflow*: `tests` (PC) then `build` for Windows, macOS, Android32, Android64, then `package`.
3. **The first run of each platform builds FFmpeg + x264, which is slow** (tens of minutes; Windows can take over an hour). The result is cached by the hash of `scripts/build-ffmpeg.sh` and `versions.env`, later runs take minutes.
4. One platform failing does not stop the others (`fail-fast: false`). If a job fails, send the first `error:` / `build-ffmpeg:` line of that job.
5. The **Build Output** artifact holds the `.geode` with every platform inside.

## B. Your own machine with the Geode CLI
Needs Git, CMake and the [Geode CLI](https://github.com/geode-sdk/cli/releases) **4.0.0 or newer** (Geode v6 needs Clang 19+ / MSVC 19.44+ for the mod build).
```bash
geode sdk install
geode sdk update 6.0.0       # the SDK named in mod.json (if the CLI asks: geode sdk install-binaries)

# 1) FFmpeg libraries for the platform (Android needs the NDK, nasm, pkg-config; run on Linux/macOS/WSL)
export ANDROID_NDK_ROOT=/path/to/ndk
scripts/build-ffmpeg.sh android64
scripts/build-ffmpeg.sh android32

# 2) the mod
geode build -p android64 --ndk "$ANDROID_NDK_ROOT"
geode build -p android32 --ndk "$ANDROID_NDK_ROOT"
geode package merge build-android32/eclipse.ffmpeg-api.geode build-android64/eclipse.ffmpeg-api.geode   # result goes into the first file
```
Windows: open "x64 Native Tools Command Prompt for VS", install MSYS2 (`pacman -S make nasm diffutils pkgconf git`), run `scripts/build-ffmpeg.sh windows` in an MSYS2 shell that has the MSVC environment (`msys2_shell.cmd -use-full-path -here`), then `geode build`.
macOS: `brew install nasm pkgconf`, `scripts/build-ffmpeg.sh macos`, `geode build`.

## The mod id
`mod.json` has the id `eclipse.ffmpeg-api`. Echo, XdBot and Eclipse look for exactly that, and XdBot even lists it as a required dependency. The mod announces itself in the Geode log; with any other id it logs a warning instead. `scripts/set-mod-id.py dropin` puts the id back, `scripts/set-mod-id.py <name>` makes a `<name>.ffmpeg-api` build (other mods will then say FFmpeg API is not installed).

## Tests on a PC
```bash
X264_SYSTEM=1 FF_MINIMAL=1 scripts/build-ffmpeg.sh linux   # reduced FFmpeg 9.0.3, a few minutes (needs nasm libx264-dev)
pip install av numpy                                       # and: ffmpeg, libfmt-dev, g++
test/run_tests.sh
```
The tests run the real Recorder, AudioMixer, configuration, log and glue code (`main.cpp`, `settings_ui.cpp` on a mock Geode that copies the real construction order of the settings nodes) against real FFmpeg 9.0.3. Sanitizers: `SANITIZE=thread test/run_tests.sh`, `SANITIZE=address,undefined test/run_tests.sh`.

## Common failures
| Message | Fix |
|---|---|
| `FFmpeg libraries for '<plat>' not found` | `scripts/build-ffmpeg.sh <plat>` was not run (or the CI cache is empty) |
| `cannot fetch x264` | The machine cannot reach `code.videolan.org` or the GitHub mirror; change `X264_REPO` in `scripts/versions.env` |
| Windows: wrong `link` | The script renames MSYS2's `/usr/bin/link.exe`; run it in a shell that has MSVC loaded |
| `static assertion failed` in `recorder.cpp` | FFmpeg is not 9.0.x: re-sync the enums of `render_settings.hpp` |
| Game crashes when opening the gear | Old build (before v2.2.0): the red-row painting touched a settings node while it was still being built |
