# Settings (the gear of the mod)

**Vietnamese: [SETTINGS.vi.md](SETTINGS.vi.md)**

Rows in **red** are advanced: wrong values can slow rendering down or make Android kill the game. The **Reset** button at the bottom restores every default.
"Auto" / 0 means the mod decides from the device (CPU cores, free RAM) and the frame size.

## Render speed and weak phones
| Setting | Default | What it does |
|---|---|---|
| Device profile | Auto | Low-end: 2-frame queue, 2 threads, `ultrafast`. Balanced: 4 frames, 4 threads, `veryfast`. High-end: 6 frames, 6 threads, `faster`. Auto = 4 cores or fewer, or under 3.6 GB RAM, is low-end; 8+ cores and 7.5+ GB is high-end |
| Encode on a worker thread | Auto (on) | The game renders the next frame while the previous one is encoded |
| **Frame queue (frames)** 🔴 | 0 = auto | Frames waiting for the encoder. **Memory = frames x frame size** (1080p RGBA is about 8 MB, 4K about 33 MB) |
| **Queue memory cap (MB)** 🔴 | 0 = auto | Upper limit of the queue (32 / 96 / 256 MB by profile). The queue shortens itself to fit |
| Colour conversion threads | 0 = auto | Threads that convert the game's RGB frames for the encoder |
| Colour conversion quality | Auto | Fast / Normal / Best |
| x264 speed preset | Auto | libx264 only. Faster presets render sooner at the same bitrate with slightly lower quality |
| Video colour matrix | Auto | Auto converts and tags HD as BT.709 (right colours in every player). `BT.601 (old look)` keeps the old shifted colours. If the recorder supplies its own colorspace filter, Auto leaves colours alone |
| Fallback encoder | On | If the chosen encoder cannot start (hardware encoders often cannot) try libx264, then mpeg4, instead of failing |
| Low-memory guard | On | Under 900 MB free RAM the queue becomes 1 frame; under 400 MB it is switched off |

## Audio and sync
| Setting | Default | What it does |
|---|---|---|
| Audio bitrate (kbps) | 128 | AAC bitrate |
| Audio length | Fit to video length | Stretches the audio only when it differs from the video by **at most 120 ms in total**, so the pitch never changes and the sound can never be put more than 120 ms out. A bigger difference is NOT hidden: it is written to the log (`SYNC REPORT`) and shown as a toast when the sound is short or a capture does not match; longer audio is cut where the video ends, shorter audio gets silence at the end. `Never change speed` leaves the audio alone |
| Audio offset (ms) | 0 | Positive delays the audio, negative plays it earlier (+-30 s). The length stays the same. Use it when one device is always off. If the music starts late on a slow device, the `sound map` line of the render log says when the first sound starts: enter that as a negative number (10 s late = -10000) |
| Cut audio where the video ends | On | Audio longer than the video (a whole song on a short render) is cut where the video ends, like ffmpeg's `-shortest`; shorter audio gets silence at the end. Turn it off to keep all of it |
| **Max audio stretch (%)** 🔴 | 10 | Percentage limit of the fit above; the fit never goes over 120 ms whatever this says. 0 = never stretch |

## Output file
| Setting | Default | What it does |
|---|---|---|
| Fast start (web-friendly mp4) | Off | Puts the index of the final video in front of the data, so it starts playing at once when sent or previewed (Discord, browsers). It rewrites the whole file, which got a 3 GB-RAM tablet's game killed after the sound was mixed, so it is off by default. When on, it runs only on files up to 64 MB with at least 1 GB of free RAM, works on a copy, and a failure keeps the finished file with its sound |

## Presets, benchmark and log buttons
| Setting | What it does |
|---|---|
| Preset + **Apply selected preset** | Low-end phone / Balanced / High-end / Max quality / **Heavy-level-safe**. A preset only changes the settings it lists. Heavy-level-safe (Impossible-list levels such as Open Window): 2-frame queue, 96 MB cap, 2 scaler threads, `veryfast`, fast scaler, so the encoder stays small and the game keeps its RAM and CPU. Reopen the window to see the new values |
| **Copy settings as JSON** / **Paste settings from JSON** | Back up or share your settings as plain text (`{"queue-frames": 2, ...}`). A pasted text with any mistake (unknown setting, wrong kind of value) changes nothing |
| **Run benchmark** | Encodes 120 synthetic 1080p frames with your current settings in the background and shows frames per second. Measures the encoder only, not the game. Refused while a render is running. Over 300 fps it gets a little cocky |
| **Open log folder** / **Copy last log** | Desktop opens the folder. Copy puts the last 200 lines of the newest render log on the clipboard (on Android, where a folder cannot be opened, the first button does this too) |

## Logs
| Setting | Default | What it does |
|---|---|---|
| Render log | On | One log file per render |
| Render logs to keep | 20 | How many files stay |
| Copy other mods' log lines | Recorder mods + warnings | Echo/Eclipse: every line; other mods: warnings and errors only. `All mods`: everything (huge). `Off`: only this mod |
| **Verbose FFmpeg log** 🔴 | Off | Adds FFmpeg's detailed messages. Slows rendering and makes huge logs; only for bug hunting |

## Tuning a weak phone (Galaxy A52s, Tab A9...)
1. Leave everything on **Auto** first. The mod picks the profile and limits the RAM.
2. Still crashing: `Device profile = Low-end phone`, `Frame queue = 1`, or `Encode on a worker thread = Off`.
3. Slow: open the log and read the `Render profile` line. `RENDER-BOUND` = the game itself is slow (encoder settings will not help); `ENCODER-BOUND` = the encoder is the limit (faster preset, lower resolution/bitrate).
4. Audio always a bit early or late: use `Audio offset`.
