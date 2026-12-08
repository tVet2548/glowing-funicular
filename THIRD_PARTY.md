# Third-party components

| Component | Version | License | How it is used |
|---|---|---|---|
| FFmpeg (libavcodec, libavformat, libavfilter, libavutil, libswscale, libswresample) | n9.0.3, `https://github.com/FFmpeg/FFmpeg` | LGPL-2.1+; **GPL-2.0+ in this build** because libx264 is enabled | Linked statically (`scripts/build-ffmpeg.sh`) |
| x264 | branch `stable` of `https://code.videolan.org/videolan/x264` (commit written to `BUILDINFO.txt` of each build) | GPL-2.0+ | Linked statically into FFmpeg |
| nv-codec-headers | n12.2.72.0 | MIT | Windows build only (NVENC) |
| AMF headers | v1.4.35 | MIT | Windows build only (AMD encoder) |

Because x264 is linked in, the binary mod is GPL-2.0-or-later as a whole. Its corresponding source is this repository plus the pinned upstream sources above; the exact build recipe is `scripts/build-ffmpeg.sh` with `scripts/versions.env`.
`include/*.hpp` are the public API headers of FFmpeg API v2 (kept identical for compatibility), see docs/SUBMIT_TO_INDEX.md before publishing.
