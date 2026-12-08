# v2.4.1
- Fixed: **video with no sound on some phones** (seen: Redmi, Android 15, a 560 MB render). `mixVideoRaw` / `mixVideoAudio` wrote the whole video first and the audio after it, so every audio packet sat at the very end of the mp4, hundreds of MB away from its picture. The file was valid (the same data played with sound where the player copes) but many Android players give up on a track that far away and play it silent. Audio is now encoded in step with the video packets, so the two are interleaved in time order like the ffmpeg command line does it. The video stream is copied bit for bit, length and sound are unchanged
- The `SYNC REPORT` and `sound map` log lines now come before the copy starts, so they are in the log even if the game dies during the mux
- Test: `verify.py audio` fails a file whose audio is not interleaved with the video

# v2.4.0
- **Geode v6.0.0 / Geometry Dash 2.2091 (2.209).** `mod.json` now asks for Geode 6.0.0 and GD 2.2091. Geode v6 dropped `std::filesystem` from its API: `Mod::getSaveDir()` returns `asp::fs::Path`, so the mod converts it once (`glue::saveDir()`); the public ABI in `include/*.hpp` still uses `std::filesystem::path`, so Echo / XdBot / Eclipse keep working unchanged. `openFolder` gets an `asp::fs::Path`. Events, settings buttons, clipboard and notifications needed no change
- **FFmpeg 9.0.3** (was 7.0): libavcodec 63, libavformat 63, libavfilter 12, libswscale 10, libswresample 7. The encoding code was moved to the new APIs where FFmpeg removed the old ones; every feature, option and test result is the same
- Audio offset range is now +-30 s (was +-2 s): a slow device can start the music 10 s late and the setting could not correct it. The render log has a new `sound map` line (when the first sound starts, loudness per 5 s) to read that delay from
- Tidy: the benchmark Easter egg function is split over two lines

# v2.3.0
- Fixed: **audio out of step on heavy levels** (Impossible-list levels such as Open Window). The mixer used to speed the audio up or down so that its length matched the video, however big the difference was. That only fixes the two ends: with a capture that is longer than the video, or a song a few percent longer than the level, the pitch changed and the middle was off by seconds. Now the audio is only fitted when the difference is at most **120 ms** in total, so this library can never put the sound more than 120 ms out anywhere. A bigger difference is reported (log line `SYNC REPORT`, and a toast when the sound is short or the capture does not match) and left alone: longer audio is cut where the video ends, shorter audio gets silence at the end
- `mixVideoRaw`: when the lengths disagree the capture rate is no longer taken from the length. It is the nearest standard rate (44.1 / 48 kHz ...), or the rate seen in an earlier clean render (remembered between sessions)
- The video side was checked and is not the cause: the queue blocks the game instead of dropping frames and every frame gets its own timestamp. The log now shows the slowest game frame and how many took over 100 ms, so a lagging level is visible next to the sync report
- New: **Presets** (Low-end phone, Balanced, High-end, Max quality, **Heavy-level-safe**), plus "Copy settings as JSON" / "Paste settings from JSON" to back up or share settings
- New: **Benchmark** button (120 synthetic 1080p frames with your current settings, result as frames per second), and a small Easter egg for very fast machines
- New: **Render logs** buttons: open the log folder (desktop) or copy the end of the newest log to the clipboard (always, also Android)
- New (optional, **off by default**): **Fast start** (`+faststart`) for the mp4 that gets the sound. A first version rewrote the file inside the final mux and, on a Samsung SM-X210 (3.4 GB RAM, 350 MB free, 190 MB render), the game died in that rewrite after the sound was mixed, so the recorder kept the silent video. It now runs after the file is complete, on a copy that replaces it only when it checks out, and only for files up to 64 MB with 1 GB of free RAM
- Memory info on Windows and macOS (`sysinfo.hpp`): the device profile and the low-memory guard now see RAM there too
- Internals: `main.cpp` split into `main.cpp` (entry), `session.cpp` (log, marker, watchdog) and `vtable.cpp` (what recorder mods call). `include/*.hpp` is untouched: the ABI is the same
- Tests: click-track sync tests (the sound must be where it should be, at 12 s with 5 % / 20 % mismatch, short, long, song and capture), a slow-encoder test with a 1-frame queue, tests for the new buttons, and the same suite under ThreadSanitizer

## Phase 1 (included in v2.3.0)
- Fixed: the sound can no longer be lost silently. A mux that fails (full storage, no sound track) shows a toast; storage that is nearly full is announced before the mux; the free space is checked again while it runs, and a half-written mp4 is removed
- Fixed: frame counters and the output path are kept per recorder (two recorders at once used to mix their numbers); one watchdog thread for the process instead of one detached thread per `stopRecorder`
- A short welcome toast the first time the mod runs after an install
- Internals: `$on_mod(Loaded)` instead of `$execute`

# v2.2.0
- Fixed: the game crashed when the settings (gear) were opened. The red advanced rows were painted from inside the settings node's own initialisation
- The mod id is `eclipse.ffmpeg-api` again and the mod is now called FFmpeg API Extended (author Luminol): Echo and XdBot looked for that id and said FFmpeg API was not installed
- Audio longer than the video is cut where the video ends (setting `Cut audio where the video ends`); a `colorspace=` prefix in the filter text is accepted
- Less duplicated code: one packet drain, one exception guard, one mix start, one file report

# v2.1.0 (as "FFmpeg API Reborn")
- Rewritten encoder: worker thread + memory-bounded frame queue, flip inside the scaler, multi-threaded scaler, NV12 for MediaCodec
- Device profile (low-end / balanced / high-end) picked automatically; low-memory guard
- Fallback encoders (libx264, mpeg4) when the chosen one cannot start; codec names such as `h264` resolve like in the ffmpeg CLI
- Fixed: AAC track without AudioSpecificConfig (Android "Source Error"), WAV/PCM input in `mixVideoAudio`, missing encoder flush, colorspace + vflip together
- Colours: BT.709 conversion and tags for HD (BT.601 for SD); setting to keep the old look
- Audio: sync offset, fit / keep speed, maximum stretch, bitrate; clipping guard; disk space check before muxing
- Render log: device info, mod settings, loaded mods, render profile (render-bound or encoder-bound), memory, other mods' log lines, interrupted-render detection
- Settings window with red advanced rows and a reset button
