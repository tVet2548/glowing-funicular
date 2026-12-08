# FFmpeg API Extended

Video encoding and audio muxing for recorder mods (Echo, XdBot, Eclipse Menu and others), compatible with FFmpeg API v2. By **Luminol**.

- **Faster on weak phones**: a memory-bounded frame queue on a worker thread, free vertical flip, threaded colour conversion, an x264 preset chosen for the device.
- **Audio that plays everywhere**: no more "Source Error", WAV/48 kHz works, audio is cut where the video ends, offset / fit / bitrate settings.
- **Does not give up**: a failing hardware encoder falls back to libx264 / mpeg4, and nothing is allowed to crash the game.
- **Correct colours**: HD is converted and tagged BT.709.
- **A render log per render**: device info, settings, loaded mods, every step, other mods' log lines, a speed profile.

Open the settings (gear) to tune it. Red rows are advanced settings that can slow rendering down or crash the game.

Replaces the original FFmpeg API (same mod id `eclipse.ffmpeg-api`): delete the original before installing this one. Based on the public API of FFmpeg API by Eclipse Team, maxnu and Prevter.
