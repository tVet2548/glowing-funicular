# TODO

**Vietnamese: [TODO.vi.md](TODO.vi.md)**

## Not done on purpose
### Virtual `ffmpeg.exe` on Windows (asked for, NOT implemented)
The idea: hook the file-exists check for `ffmpeg.exe` inside Geode, answer "yes" and run the work in this mod. Why it is not in this release:
- **It breaks XdBot.** XdBot uses this mod only when `ffmpeg.exe` is *not* found (`return !foundExe && foundApi;` in `renderer.cpp`). A fake "exists" makes it take the exe route, and nothing answers there.
- **Echo does not use the API on Windows.** Its strings show `ffmpeg.exe was not found. Place it next to Geometry Dash.`, a `CreateProcessW` call, and the command line `"{}" -y -nostdin -loglevel error -f rawvideo -pix_fmt {} -s {}x{} -r {} -probesize 32 -analyzeduration 0 -fflags nobuffer -i {} -an ... "{}"` where `-i` is the named pipe `\\.\pipe\echo-film-v-{}` that Echo itself creates and fills with frames. Merging also needs `ffprobe.exe`.
- A fake needs more than "exists": hook `CreateProcessW`, give the caller a process handle that `WaitForSingleObject` / `GetExitCodeProcess` accept, read the pipe, parse that exact command line, feed `Recorder`. Those are process-wide hooks inside a game that runs dozens of mods, and none of it can be tested without a Windows machine. A bug there crashes the game, not just this mod.
- Android and macOS do not need a fake: XdBot and Echo use the API there (`shouldUseAPI()` is `true` outside Windows).

If you still want it: needs a Windows test machine, the exact command lines of every mod to support (Echo above is known), and it must fail closed (anything it does not recognise goes to the real function untouched).

## To do
- [ ] **Run the first CI build of every platform and fix what it finds.** Only Linux (tests) and Android (user build) have run; the Windows and macOS FFmpeg recipes in `scripts/build-ffmpeg.sh` are untested.
- [ ] Test on real devices: Android 9 (done by the author), Android 16 / One UI 8, Galaxy A52s, Windows, macOS.
- [ ] Check the new Windows/macOS memory code in `src/sysinfo.hpp` on a real machine (it only passed a syntax check against stub headers).
- [ ] MediaCodec surface input (skip the CPU colour conversion on phones). See the TODO in `src/recorder.cpp`.
- [ ] Build libx265 / libvpx / libaom like the original (more encoders in `getAvailableCodecs`).
- [ ] iOS build.
- [ ] Port to Geode 6 when it is stable (ABI changes).
- [ ] Confirm on a real heavy level (Open Window) that the log shows `SYNC REPORT ... OK`. If it says MISMATCH the recorder mod is skipping frames or capturing audio out of step: that is on its side, the log shows by how much.
- [ ] `+faststart` is only applied to the file that gets the sound; a video-only render is not rewritten.
- [ ] Legal: `LICENSE` is MIT but the binary contains GPL code (libx264); the public headers come from the original mod. Decide the license and ask the original authors before publishing (docs/SUBMIT_TO_INDEX.md).
- [ ] If the mod goes to the Geode index, it cannot use the id `eclipse.ffmpeg-api` unless the Eclipse team agrees.

## Done in v2.3.0
- [x] Audio desync on heavy levels: bounded fit (120 ms), SYNC REPORT, no pitch change.
- [x] Presets (with Heavy-level-safe), benchmark, log buttons, `+faststart`, memory info on Windows/macOS, `main.cpp` split.

## Done in v2.2.0
- [x] Crash when opening the settings (gear): red-row painting ran inside the settings node's own `init`.
- [x] Mod id `eclipse.ffmpeg-api` again (Echo and XdBot said "not installed"; XdBot failed to load without it).
- [x] Audio longer than the video is cut (XdBot sends a whole song); `colorspace=` prefix tolerated; RGB24 input tested.
- [x] Duplicated code removed (packet drain, exception guard, mix start, file report).
