#pragma once
// Every setting of mod.json with its default, and whether it can hurt (shown red in the settings window).
// One table serves the "reset" button and the test that keeps mod.json in step (test/check_settings.py).
namespace settings {
struct Def { const char* key; char kind; /* b bool, i int, s string */ bool b; long long i; const char* s; bool danger; };
inline constexpr Def kDefs[] = {
    {"preset", 's', false, 0, "Balanced", false},
    {"profile", 's', false, 0, "Auto", false},
    {"async-encode", 's', false, 0, "Auto", false},
    {"queue-frames", 'i', false, 0, "", true},
    {"queue-memory-mb", 'i', false, 0, "", true},
    {"scaler-threads", 'i', false, 0, "", false},
    {"scaler-quality", 's', false, 0, "Auto", false},
    {"x264-preset", 's', false, 0, "Auto", false},
    {"color-matrix", 's', false, 0, "Auto (BT.709 for HD)", false},
    {"encoder-fallback", 'b', true, 0, "", false},
    {"low-memory-guard", 'b', true, 0, "", false},
    {"audio-bitrate", 'i', false, 128, "", false},
    {"audio-sync", 's', false, 0, "Fit to video length", false},
    {"audio-offset-ms", 'i', false, 0, "", false},
    {"audio-trim", 'b', true, 0, "", false},
    {"audio-max-stretch", 'i', false, 10, "", true},
    {"fast-start", 'b', false, 0, "", false},
    {"render-log", 'b', true, 0, "", false},
    {"log-keep", 'i', false, 20, "", false},
    {"mirror-logs", 's', false, 0, "Recorder mods + warnings", false},
    {"verbose-ffmpeg-log", 'b', false, 0, "", true},
};
} // namespace settings
