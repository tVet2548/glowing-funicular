# FFmpeg API Extended

Video recording and audio muxing for Geometry Dash recorder mods (Echo, XdBot, Eclipse Menu...). Author: **Luminol**.
It keeps the public API of FFmpeg API v2 and the mod id `eclipse.ffmpeg-api`, so the mods that look for it find it.

**Vietnamese: [README.vi.md](README.vi.md)**

## What you get over the original v2.0.0
- **Weak phones can render.** Frames go through a memory-bounded queue to a worker thread, the vertical flip is free, colour conversion is threaded, the x264 preset follows the device, and a low-memory guard shrinks everything when RAM is short.
- **Sound everywhere.** The AAC track carries its AudioSpecificConfig (no more "Source Error"), WAV/48 kHz works, audio longer than the video is cut where the video ends, and there is an offset / fit / bitrate setting.
- **It does not crash.** Every entry point catches exceptions, odd sizes and missing hardware become error messages, and a failing encoder falls back to libx264 / mpeg4.
- **Right colours.** HD is converted and tagged BT.709.
- **A log for every render:** device info, settings, loaded mods, each step, other mods' log lines, a speed profile (render-bound or encoder-bound), and a note when the game died mid-render.
- **Settings window:** advanced rows are red, a button resets everything.

## Install
1. Delete every other FFmpeg API from the mods folder: `eclipse.ffmpeg-api.geode` (the original, same id), `reborn.ffmpeg-api.geode`, `local.ffmpeg-audio-fix.geode`.
2. Put `eclipse.ffmpeg-api.geode` (this mod) in the mods folder and enable it.
3. Restart the game. The Geode log says `FFmpeg API Extended v2.4.0 is up`.

Echo and XdBot refuse to render when no mod with the id `eclipse.ffmpeg-api` is loaded; that was the "not installed" message.
On Windows, XdBot only uses this mod when its *ffmpeg.exe path* setting does not point to a real `ffmpeg.exe`.

## Layout
```
mod.json  CMakeLists.txt  about.md  changelog.md  support.md  logo.png  LICENSE  THIRD_PARTY.md
include/   public API headers of FFmpeg API v2
src/       recorder.cpp  audio_mixer.cpp  config.hpp  main.cpp  settings_ui.cpp  + small helpers
cmake/     ffmpeg.cmake (links the prebuilt static FFmpeg)
scripts/   build-ffmpeg.sh  versions.env  set-mod-id.py
test/      run_tests.sh, mock Geode, helpers
docs/      SETTINGS  LOGGING  COMPATIBILITY  SUBMIT_TO_INDEX   (English + .vi.md)
```
Start with [BUILD_GUIDE.md](BUILD_GUIDE.md). Open work and known limits: [TODO.md](TODO.md).

## License
`LICENSE` covers the source of this repository. The binary also contains FFmpeg and libx264, which are GPL (see THIRD_PARTY.md).
