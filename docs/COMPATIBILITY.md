# Compatibility

**Vietnamese: [COMPATIBILITY.vi.md](COMPATIBILITY.vi.md)**

| | |
|---|---|
| Mod id | `eclipse.ffmpeg-api`. Echo and XdBot test exactly this id with `Loader::isModLoaded` (XdBot also lists it as a required dependency, without it XdBot does not even load). The original mod with the same id must be deleted before installing this one |
| API for other mods | **FFmpeg API v2**: the same headers (`include/*.hpp`, apart from `filterFrame` moved out of line for MSVC), the same `VTABLE_VERSION` (through `FetchVTableEvent`: Echo, XdBot, Eclipse and other recorders), the same `ffmpeg::Recorder` / `ffmpeg::AudioMixer` signatures. The layout of `Recorder::Impl` (ABI) is unchanged: extra state lives in a table of its own |
| Geometry Dash | `"gd": "*"` (the mod uses no GD bindings), so it does not depend on 2.2074 / 2.2081 / 2.209x |
| Geode | Built for **5.11.x** (Echo needs 5.11.1; 5.11.2 fixed the GD 2.209 crash). Geode 6.0 (alpha) changes the ABI: rebuild with SDK 6 when it is stable |
| Platforms | Android 32/64-bit (Android 6+, so Android 9 and newer run it), Windows 64-bit, macOS (Intel + Apple Silicon). Not iOS yet |
| Hardware encoders | Android: `h264_mediacodec` (the mod gives FFmpeg the JavaVM at start). Windows: NVENC, AMF, Media Foundation, D3D11VA. macOS: VideoToolbox. `libx264` and `mpeg4` are always there |

## Behaviour that differs from v2.0.0 (on purpose)
- HD colour is converted and tagged BT.709 (the old build converted with BT.601 and did not tag, so players showed shifted colours). *Video colour matrix = BT.601* gives the old picture back.
- A keyframe every second (`gop = fps`); the x264 preset follows the device (`veryfast` on Balanced) instead of `medium`.
- An encoder that cannot start falls back to libx264, then mpeg4 (switch off with *Fallback encoder*). Codec names like `h264` are understood like `ffmpeg -c:v h264`.
- Odd sizes with YUV 4:2:0 are refused with a clear message (before, the encoder failed or hung).
- The FFmpeg C functions (`av_*`, about 13,000 symbols) are no longer exported from the mod's library on Android/Linux; only the C++ API is. A mod that called `av_*` from this library will not work (no recorder mod needs that).
- Audio longer than the video is cut where the video ends (XdBot sends a whole song); switch off with *Cut audio where the video ends*.
- A colorspace filter text with the `colorspace=` prefix (XdBot) is accepted.
- `mixVideoAudio` only stretches when the lengths differ by at most 10% (it used to stretch whatever the difference); `mixVideoRaw` still derives the speed from the length.
- `stop()` must be called before a `Recorder` is destroyed (as before); the vtable path does it for you.

## Windows and `ffmpeg.exe`
Echo on Windows runs a real `ffmpeg.exe` (it does not use the API); XdBot uses this mod only when no `ffmpeg.exe` is found. This mod does not fake `ffmpeg.exe`: the reasons are in TODO.md.

## Not verified on real hardware
The PC tests (real FFmpeg 9.0.3 + a mock Geode) cover the encoding, muxing, configuration, log and settings code. Not run here: the FFmpeg builds for Windows/macOS, a full build against the real Geode SDK for those platforms, and runs on phones other than the author's. The first CI run of each platform may need small fixes (see BUILD_GUIDE.md).
