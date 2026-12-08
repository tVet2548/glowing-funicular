# Logging

**Vietnamese: [LOGGING.vi.md](LOGGING.vi.md)**

Every render writes one file `render-YYYYMMDD-HHMMSS-mmm.log` in the `render-logs/` folder of the mod. Its path is printed in the Geode log (`Render log: ...`).
The log starts when `initRecorder` is called (a probe recorder that is created and dropped leaves no file) and every line is flushed at once, so it survives a crash.

## Layout
1. `===== INFO DEVICE =====`: maker, model, Android, SDK, One UI, chip, ABI (from the system properties, the same source as `getprop`), CPU cores, RAM total/free; Geode, GD and mod versions; **every setting** of the mod; **the list of loaded mods**.
2. `===== RENDER LOG =====`: each step with a time `[+12.345s]` and a thread `[t3]`.

## What part 2 contains
- `initRecorder`: codec, size, fps, bitrate, pixel format, free space.
- `Device:` and `Settings resolved:`: what kind of device the mod thinks it is and the numbers it chose (queue length, threads, preset).
- `Recorder ready:` the encoder that really runs (also after a fallback), pixel format, colour, filter, queue (MB).
- `progress:` every 5 s: frames, the game's memory and free RAM. If Android kills the game for lack of RAM the last lines show it draining.
- `Render profile (per frame)`: time the game spent drawing / handing the frame over / encoder work / waiting for a free queue slot, and the verdict **RENDER-BOUND** or **ENCODER-BOUND**.
- `audio is X s longer than the video: cut at the end of the video` (setting *Cut audio where the video ends*).
- `video file:` the tracks of the video just made.
- `mixVideoRaw` / `mixVideoAudio`: audio vs video length, the sample rate used and why, offset, bitrate, level (peak/RMS, silent or not), time taken.
- `sound map`: when the first sound above -40 dB / -20 dB starts and the loudness per 5 s of the audio that goes into the file. If the music starts late on a slow device the first loud time shows by how much (see Audio offset).
- `SYNC REPORT`: video seconds, audio seconds, the difference in ms, what was done, and `OK` or `MISMATCH`. MISMATCH means the audio was not stretched to hide a difference bigger than 120 ms: the recorder mod skipped frames or captured the audio out of step (heavy level?).
- In the render profile: `game frame time: worst ... ms, N frame(s) over 100 ms`. A heavy level lags in bursts; the video still has every frame, so this shows the lag next to the sync report.
- `[ffmpeg] ...` lines: FFmpeg/x264 messages. `[mod.id LEVEL] ...` lines: Geode log of other mods (setting *Copy other mods' log lines*).
- `WATCHDOG`: 45 s after the recording stopped the recorder never asked for audio to be mixed.
- The last line, `===== END: ... =====`:

| Verdict | Meaning |
|---|---|
| `OK: the output has a working audio track` | The file has valid sound |
| `NOTE: ... the captured audio was silent` | Muxing worked but the recorder handed over only zeros (capture problem on its side) |
| `MUX FAILED` | The mux failed, the reason is on the same line (for example the disk is full) |
| `PROBLEM: ...` | The output has no audio track / an empty one / no AAC header |

## Interrupted renders
When a render starts the mod creates the file `.render-in-progress`; it is removed when the render and the audio mix are done. If it is still there at the next start, the mod appends `this render did NOT finish normally` to the **end of the old log** and warns in the Geode log. Read the last `progress:` lines to see where the game stopped and how much RAM was left.
