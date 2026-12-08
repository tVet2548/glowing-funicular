// Drives Recorder, AudioMixer and the config logic directly against the real FFmpeg libraries (no Geode glue).
//   lib_tests config | codecs | errors <dir>
//   lib_tests record <codec> <vflip 0|1> <colorspace|-> <hw 0|2|7> <out.mp4> [k=v ...]
//   lib_tests mixraw <video> <f32.raw> <out> [k=v ...] | mixfile <video> <audio> <out> [k=v ...]
// k=v: async queue mem threads quality matrix fallback lowmem preset | offset fit stretch trim bitrate | size=WxH frames=N pix=rgb24
// Prints "OK ..." / "FAIL ..." lines, exit code 1 on failure. Pixel/stream checks happen in run_tests.sh.
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <span>
#include <string>
#include <vector>
#include "audio_mixer.hpp"
#include "audio_stats.hpp"
#include "benchmark.hpp"
#include "config.hpp"
#include "sysinfo.hpp"
#include "frames.hpp"
#include "log_tools.hpp"
#include "presets.hpp"
#include "recorder.hpp"

namespace cfg = ffmpeg::config;
static int g_fail = 0;
#define CHECK(c, msg) do { if (!(c)) { std::printf("FAIL %s\n", msg); ++g_fail; } else std::printf("OK %s\n", msg); } while (0)
#define CHECK_ERR(r, text, msg) do { auto _r = (r); bool ok = _r.isErr() && _r.unwrapErr().find(text) != std::string::npos; \
    if (!ok) std::printf("FAIL %s (got: %s)\n", msg, _r.isErr() ? _r.unwrapErr().c_str() : "no error"); else std::printf("OK %s\n", msg); g_fail += !ok; } while (0)

static cfg::Values g_values; static int g_w = 320, g_h = 240, g_frames = 45, g_bpp = 4;
static void apply(int argc, char** argv, int from) {
    for (int i = from; i < argc; ++i) {
        std::string a = argv[i]; auto eq = a.find('='); if (eq == std::string::npos) continue;
        std::string k = a.substr(0, eq), v = a.substr(eq + 1); int n = std::atoi(v.c_str());
        if (k == "async") g_values.async = n; else if (k == "queue") g_values.queueFrames = n; else if (k == "mem") g_values.queueMemMb = n;
        else if (k == "threads") g_values.scalerThreads = n; else if (k == "quality") g_values.scalerQuality = n; else if (k == "matrix") g_values.matrix = n;
        else if (k == "fallback") g_values.fallback = n != 0; else if (k == "lowmem") g_values.lowMemoryGuard = n != 0; else if (k == "preset") g_values.x264Preset = v;
        else if (k == "offset") g_values.audioOffsetMs = n; else if (k == "fit") g_values.syncFit = n != 0; else if (k == "stretch") g_values.maxStretchPct = n;
        else if (k == "bitrate") g_values.audioBitrateKbps = n; else if (k == "trim") g_values.audioTrim = n != 0; else if (k == "faststart") g_values.faststart = n != 0; else if (k == "learned") cfg::learnedRate() = static_cast<int>(n); else if (k == "pix") g_bpp = v == "rgb24" ? 3 : 4; else if (k == "frames") g_frames = n;
        else if (k == "size") std::sscanf(v.c_str(), "%dx%d", &g_w, &g_h);
    }
    cfg::set(g_values);
}

static void configTests() {
    { auto d = sysinfo::device(); CHECK(d.ramTotalMb > 0 && d.ramAvailMb > 0 && d.ramAvailMb <= d.ramTotalMb && sysinfo::rssMb() > 0, "sysinfo: RAM total/free and this process are known"); }
    using cfg::Device; const size_t k1080 = 1728u * 1080 * 4, k4k = 3840u * 2160 * 4;
    CHECK(cfg::detectProfile(Device{8, 6000, 3000}) == cfg::kBalanced, "profile: 8 cores / 6 GB = balanced");
    CHECK(cfg::detectProfile(Device{4, 8000, 4000}) == cfg::kLow, "profile: 4 cores = low-end");
    CHECK(cfg::detectProfile(Device{8, 3000, 1500}) == cfg::kLow, "profile: 3 GB RAM = low-end");
    CHECK(cfg::detectProfile(Device{8, 12000, 6000}) == cfg::kHigh, "profile: 8 cores / 12 GB = high-end");
    CHECK(cfg::detectProfile(Device{8, -1, -1}) == cfg::kBalanced, "profile: unknown RAM = balanced");
    auto r = cfg::resolve({}, Device{8, 6000, 3000}, k1080);
    CHECK(r.async && r.queueFrames == 4 && r.scalerThreads == 4 && r.preset == "veryfast", "resolve: balanced 1080p = 4 frames, 4 threads, veryfast");
    r = cfg::resolve({}, Device{4, 3000, 1500}, k1080);
    CHECK(r.queueFrames == 2 && r.scalerThreads == 2 && r.preset == "ultrafast" && r.scalerQuality == 1, "resolve: low-end 1080p = 2 frames, 2 threads, ultrafast, fast scaler");
    r = cfg::resolve({}, Device{8, 6000, 3000}, k4k);
    CHECK(r.queueFrames == 3, "resolve: 4K frames cut the queue to fit the 96 MB cap");
    r = cfg::resolve({}, Device{4, 3000, 1500}, k4k);
    CHECK(r.queueFrames == 1, "resolve: 4K on a low-end phone = 1 frame");
    cfg::Values v; v.queueFrames = 12;
    CHECK(cfg::resolve(v, Device{8, 6000, 3000}, k1080).queueFrames == 12, "resolve: manual queue size is honoured when it fits");
    v.queueMemMb = 32;
    CHECK(cfg::resolve(v, Device{8, 6000, 3000}, k1080).queueFrames == 4, "resolve: manual memory cap shortens a manual queue");
    v = {}; r = cfg::resolve(v, Device{8, 6000, 300}, k1080);
    CHECK(!r.async, "resolve: under 400 MB free = async off");
    r = cfg::resolve(v, Device{8, 6000, 700}, k1080);
    CHECK(r.async && r.queueFrames == 1, "resolve: under 900 MB free = queue of 1");
    v.lowMemoryGuard = false; CHECK(cfg::resolve(v, Device{8, 6000, 300}, k1080).async, "resolve: guard off keeps async");
    v = {}; v.async = 2; CHECK(!cfg::resolve(v, Device{8, 6000, 3000}, k1080).async, "resolve: async setting Off");
    v = {}; v.x264Preset = "slow"; v.profile = cfg::kLow; r = cfg::resolve(v, Device{8, 6000, 3000}, k1080);
    CHECK(r.preset == "slow" && r.queueFrames == 2, "resolve: preset override + forced profile");
    std::map<std::string, std::string> s{{"profile", "Low-end phone"}, {"async-encode", "Off"}, {"scaler-quality", "Best"}, {"x264-preset", "Auto"}, {"color-matrix", "BT.601 (old look)"},
                                         {"audio-sync", "Never change speed"}, {"mirror-logs", "x"}};
    std::map<std::string, long long> n{{"queue-frames", 99}, {"queue-memory-mb", 5000}, {"scaler-threads", -3}, {"audio-bitrate", 9999}, {"audio-offset-ms", -99000}, {"audio-max-stretch", 250}};
    auto got = cfg::fromSettings([](const char*) { return true; }, [&](const char* k) { return n.count(k) ? n[k] : 0LL; }, [&](const char* k) -> std::string { return s.count(k) ? s[k] : "Auto"; });
    CHECK(got.profile == cfg::kLow && got.async == 2 && got.scalerQuality == 3 && got.x264Preset == "auto" && got.matrix == 1 && !got.syncFit, "settings: dropdown texts map to values");
    CHECK(got.queueFrames == 16 && got.queueMemMb == 1024 && got.scalerThreads == 0 && got.audioBitrateKbps == 512 && got.audioOffsetMs == -30000 && got.maxStretchPct == 100, "settings: numbers are clamped");
    s["profile"] = "something from a future version"; got = cfg::fromSettings([](const char*) { return true; }, [](const char*) { return 0LL; }, [&](const char* k) -> std::string { return s.count(k) ? s[k] : "Auto"; });
    CHECK(got.profile == cfg::kAuto, "settings: an unknown dropdown text means auto");
    // sync: how the capture rate is picked when only two lengths are known (see config.hpp)
    auto p = cfg::pickCaptureRate(48010, 12, 0.12, 0);
    CHECK(p.rate == 48010 && p.learn == 48000, "sync: lengths agree = fitted, and the clean match is remembered");
    CHECK(cfg::pickCaptureRate(48010, 6, 0.12, 0).learn == 0, "sync: a short video teaches nothing");
    CHECK(cfg::pickCaptureRate(50400, 12, 0.12, 0).rate == 48000, "sync: 5% too long = nearest standard rate, never a pitch change");
    CHECK(cfg::pickCaptureRate(57600, 12, 0.12, 0).rate == 48000, "sync: 20% too long = still 48 kHz");
    CHECK(cfg::pickCaptureRate(46000, 12, 0.12, 0).rate == 46000, "sync: between 44.1 and 48 kHz and no history = cannot tell, legacy guess");
    CHECK(cfg::pickCaptureRate(46000, 12, 0.12, 48000).rate == 48000, "sync: ... but the rate seen earlier decides");
    CHECK(std::abs(cfg::pickCaptureRate(44105, 20, 0.12, 48000).rate - 44105) <= 1, "sync: a clean match beats a stale rate (audio device changed)");
    CHECK(cfg::fastStartSkipReason(50ull << 20, 2000, 1ull << 30) == nullptr, "faststart: small file, enough RAM and disk = go");
    CHECK(cfg::fastStartSkipReason(190ull << 20, 2000, 1ull << 33) != nullptr, "faststart: a 190 MB render is skipped (the Samsung case)");
    CHECK(cfg::fastStartSkipReason(20ull << 20, 349, 1ull << 30) != nullptr, "faststart: 349 MB free RAM is skipped");
    CHECK(cfg::fastStartSkipReason(20ull << 20, -1, 1ull << 30) == nullptr, "faststart: unknown RAM does not block it");
    CHECK(cfg::fastStartSkipReason(60ull << 20, 4000, 70ull << 20) != nullptr, "faststart: no room for a copy is skipped");
    CHECK(!cfg::Values{}.faststart, "faststart: off by default");
    cfg::Values sv; sv.maxStretchPct = 10;
    CHECK(cfg::maxFitSeconds(sv, 180) == 0.12 && cfg::maxFitSeconds(sv, 1.0) == 0.1, "sync: the fit is capped at 120 ms, and by the percentage on short videos");
    sv.maxStretchPct = 0; CHECK(cfg::maxFitSeconds(sv, 180) == 0.0, "sync: 0 % means never stretch");
}

int main(int argc, char** argv) {
    std::string cmd = argc > 1 ? argv[1] : "";
    if (cmd == "config") configTests();
    else if (cmd == "codecs") {
        auto c = ffmpeg::Recorder::getAvailableCodecs();
        CHECK(std::is_sorted(c.begin(), c.end()), "codec list is sorted");
        CHECK(std::adjacent_find(c.begin(), c.end()) == c.end(), "codec list has no duplicates");
        CHECK(std::find(c.begin(), c.end(), "libx264") != c.end(), "libx264 is listed");
        CHECK(std::find(c.begin(), c.end(), "mpeg4") != c.end(), "mpeg4 is listed");
        CHECK(std::find(c.begin(), c.end(), "aac") == c.end(), "audio encoders are not listed");
    } else if (cmd == "record" && argc >= 7) {
        apply(argc, argv, 7);
        ffmpeg::RenderSettings s;
        s.m_codec = argv[2]; s.m_doVerticalFlip = argv[3][0] == '1'; s.m_colorspaceFilters = std::strcmp(argv[4], "-") ? argv[4] : "";
        s.m_hardwareAccelerationType = static_cast<ffmpeg::HardwareAccelerationType>(std::atoi(argv[5]));
        s.m_width = g_w; s.m_height = g_h; s.m_fps = 30; s.m_bitrate = 4000000; s.m_outputFile = argv[6];
        s.m_pixelFormat = g_bpp == 3 ? ffmpeg::PixelFormat::RGB24 : ffmpeg::PixelFormat::RGB0;
        ffmpeg::Recorder rec;
        auto r = rec.init(s);
        if (r.isErr()) { std::printf("FAIL init: %s\n", r.unwrapErr().c_str()); return 1; }
        for (int i = 0; i < g_frames; ++i) { auto w = rec.writeFrame(frame(g_w, g_h, i, g_bpp)); if (w.isErr()) { std::printf("FAIL writeFrame %d: %s\n", i, w.unwrapErr().c_str()); return 1; } }
        rec.stop(); rec.stop(); // stop must be idempotent
        std::printf("OK recorded %d frames\n", g_frames);
    } else if (cmd == "logtools" && argc == 3) {
        namespace fs = std::filesystem; fs::path d = fs::path(argv[2]) / "lt"; fs::create_directories(d);
        CHECK(logtools::latestLog(d).empty(), "logtools: empty folder = no log");
        for (auto n : {"render-20260101-000000-001.log", "render-20260102-000000-001.log", "other.log"}) { std::ofstream f(d / n); for (int i = 1; i <= 500; ++i) f << n << " line " << i << "\n"; }
        CHECK(logtools::latestLog(d).filename() == "render-20260102-000000-001.log", "logtools: newest render-*.log wins, other files ignored");
        bool cut = false; auto t = logtools::tail(logtools::latestLog(d), 200, 60000, &cut);
        CHECK(cut && std::count(t.begin(), t.end(), '\n') == 200 && t.find("line 500") != std::string::npos && t.find("line 300\n") == std::string::npos, "logtools: the last 200 lines, nothing before");
        t = logtools::tail(logtools::latestLog(d), 500, 400, &cut);
        CHECK(cut && t.size() <= 400 && t.find("line 500") != std::string::npos && t.rfind("render-", 0) == 0, "logtools: the byte cap keeps the end and starts on a whole line");
        t = logtools::tail(logtools::latestLog(d), 1000, 1000000, &cut);
        CHECK(!cut && std::count(t.begin(), t.end(), '\n') == 500, "logtools: a short file is returned whole");
    } else if (cmd == "soundmap") {
        const int r = 44100; std::vector<float> pcm(static_cast<size_t>(r) * 2 * 20, 0.f); // 20 s: silence, music from 10 s, loud from 15 s
        for (size_t i = static_cast<size_t>(r) * 10; i < static_cast<size_t>(r) * 20; ++i) { const float a = i >= static_cast<size_t>(r) * 15 ? 0.5f : 0.02f; pcm[i * 2] = pcm[i * 2 + 1] = a * std::sin(2 * 3.14159265f * 440 * i / r); }
        const auto m = soundMap(pcm, r);
        CHECK(m.find("above -40 dB at 10.0 s") != std::string::npos && m.find("above -20 dB at 15.0 s") != std::string::npos, "soundmap: says when the music starts");
        CHECK(m.find(" 0s:-120") != std::string::npos && m.find(" 15s:-9") != std::string::npos, "soundmap: loudness per 5 s");
        CHECK(soundMap(std::vector<float>(10, 0.f), r) == "sound map: too short", "soundmap: too short");
        CHECK(soundMap(std::vector<float>(static_cast<size_t>(r) * 2 * 3, 0.f), r).find("at -1.0 s") != std::string::npos, "soundmap: all silent");
    } else if (cmd == "bench" && argc == 3) {
        bench::Params p; p.width = 640; p.height = 360; p.frames = 30; p.fps = 30; p.file = std::string(argv[2]) + "/bench.mp4";
        auto r = bench::run(p);
        CHECK(r.ok && r.frames == 30 && r.fps > 0 && r.seconds > 0 && !r.setup.empty(), "bench: runs through the Recorder and reports frames per second");
        auto n = bench::summary(r, 1); CHECK(n.find("benchmark: ") == 0 && n.find("will not hold") != std::string::npos, "bench: summary says the encoder keeps up");
        bench::Result f; f.ok = true; f.frames = 120; f.seconds = 4; f.fps = 30; f.setup = "x";
        CHECK(bench::summary(f, 60).find("Below 60 fps: a render takes at least 2.0x") != std::string::npos, "bench: summary says how much slower than real time");
        f.fps = 70; CHECK(bench::summary(f, 60).find("little to spare") != std::string::npos && bench::easterEgg(70).empty() && bench::summary(f, 60).find(bench::easterEgg(450)) == std::string::npos, "bench: just enough, no joke");
        f.fps = 450; CHECK(!bench::easterEgg(450).empty() && bench::easterEgg(299.9).empty() && bench::summary(f, 60).find(bench::easterEgg(450)) != std::string::npos, "bench: the Easter egg appears from 300 fps");
        f.ok = false; f.error = "boom"; CHECK(bench::summary(f, 60) == "benchmark failed: boom", "bench: a failure is reported");
        bench::Params bad = p; bad.file = "/no/such/dir/x.mp4"; auto rb = bench::run(bad); CHECK(!rb.ok && !rb.error.empty(), "bench: unwritable output = error, no crash");
    } else if (cmd == "presets") {
        presets::Entries e; std::string err;
        for (auto& p : presets::kPresets) CHECK(presets::parse(p.json, e, err) && presets::validate(e, err) && !e.empty(), (std::string("presets: ") + p.name + " parses and names real settings").c_str());
        presets::parse(presets::find("Heavy-level-safe")->json, e, err);
        auto has = [&](const char* k, long long i) { for (auto& [key, v] : e) if (key == k) return v.i == i; return false; };
        CHECK(has("queue-frames", 2) && has("queue-memory-mb", 96), "presets: Heavy-level-safe keeps the encoder queue small");
        CHECK(presets::find("nope") == nullptr, "presets: unknown name");
        // round trip of a full export
        presets::Entries all; for (auto& d : settings::kDefs) { presets::Value v; v.kind = d.kind; v.b = d.b; v.i = d.i; v.s = d.s; all.emplace_back(d.key, v); }
        presets::Entries back; CHECK(presets::parse(presets::toJson(all), back, err) && presets::validate(back, err) && back.size() == all.size(), "presets: an export of every setting is accepted again");
        for (const char* bad : {"", "[]", "{", "{\"a\": 1,}", "{\"queue-frames\": 1.5}", "{\"queue-frames\": [1]}", "{\"queue-frames\": 2} x", "{\"queue-frames\": 99999999999}", "{\"profile\": \"Bal\\u0041\"}"})
            CHECK(!presets::parse(bad, back, err), (std::string("presets: refused ") + bad).c_str());
        presets::parse("{\"nope\": 1}", back, err); CHECK(!presets::validate(back, err) && err.find("unknown setting") == 0, "presets: unknown key refused");
        presets::parse("{\"queue-frames\": \"2\"}", back, err); CHECK(!presets::validate(back, err) && err.find("wrong kind") == 0, "presets: wrong kind refused");
        presets::parse("{\"queue-frames\": 1, \"queue-frames\": 2}", back, err); CHECK(!presets::validate(back, err) && err.find("twice") != std::string::npos, "presets: duplicate refused");
        presets::parse(" { \"profile\" : \"A \\\"q\\\" b\" } ", back, err); CHECK(back.size() == 1 && back[0].second.s == "A \"q\" b", "presets: spaces and escapes");
    } else if (cmd == "errors" && argc == 3) {
        std::string dir = argv[2];
        ffmpeg::RenderSettings s; s.m_width = 320; s.m_height = 240; s.m_fps = 30; s.m_outputFile = dir + "/err.mp4";
        {   ffmpeg::Recorder rec; s.m_codec = "no_such_codec";
            CHECK_ERR(rec.init(s), "Could not find encoder", "unknown codec is reported with its name");
            CHECK_ERR(rec.writeFrame(frame(320, 240, 0)), "not initialized", "writeFrame after a failed init is refused");
            rec.stop(); std::puts("OK stop after a failed init does not crash"); }
        {   ffmpeg::Recorder rec; s.m_codec = "aac"; // an audio encoder is not a video encoder
            CHECK_ERR(rec.init(s), "Could not find encoder", "audio encoder is refused as video codec"); rec.stop(); }
        {   ffmpeg::Recorder rec; s.m_codec = "h264"; s.m_outputFile = dir + "/byname.mp4"; // codec name instead of encoder name
            CHECK(rec.init(s).isOk(), "codec name 'h264' resolves to an encoder"); rec.stop(); s.m_outputFile = dir + "/err.mp4"; }
        {   ffmpeg::Recorder rec; s.m_codec = "libx264"; s.m_width = 0;
            CHECK_ERR(rec.init(s), "greater than zero", "zero size is refused"); rec.stop(); s.m_width = 320; }
        {   ffmpeg::Recorder rec; s.m_codec = "libx264"; s.m_width = 321;
            CHECK_ERR(rec.init(s), "must be even", "odd size is refused before the encoder sees it"); rec.stop(); s.m_width = 320; }
        {   ffmpeg::Recorder rec; s.m_codec = "libx264"; s.m_width = 20000;
            CHECK_ERR(rec.init(s), "larger than", "absurd size is refused"); rec.stop(); s.m_width = 320; }
        {   ffmpeg::Recorder rec; s.m_codec = "libx264"; s.m_outputFile = dir + "/no/such/dir/x.mp4";
            CHECK_ERR(rec.init(s), "output file", "unwritable output is reported"); rec.stop(); s.m_outputFile = dir + "/err.mp4"; }
        {   ffmpeg::Recorder rec; s.m_codec = "libx264"; s.m_outputFile = dir + "/ok.mp4";
            CHECK(rec.init(s).isOk(), "valid init works");
            CHECK_ERR(rec.writeFrame(std::vector<uint8_t>(10)), "does not match", "wrong frame size is refused");
            rec.stop(); }
        s.m_hardwareAccelerationType = ffmpeg::HardwareAccelerationType::CUDA; s.m_codec = "libx264";
        {   g_values = {}; g_values.fallback = false; cfg::set(g_values); ffmpeg::Recorder rec; s.m_outputFile = dir + "/hw.mp4";
            CHECK_ERR(rec.init(s), "hardware device", "no device + fallback off: clean error"); rec.stop(); }
        {   g_values = {}; cfg::set(g_values); ffmpeg::Recorder rec; s.m_outputFile = dir + "/hwfb.mp4";
            CHECK(rec.init(s).isOk(), "no device + fallback on: renders without the hardware device");
            for (int i = 0; i < 5; ++i) { rec.writeFrame(frame(320, 240, i)); }
            rec.stop(); }
    } else if ((cmd == "mixraw" || cmd == "mixfile") && argc >= 5) {
        apply(argc, argv, 5);
        geode::Result<> r = geode::Ok();
        if (cmd == "mixraw") {
            std::ifstream f(argv[3], std::ios::binary | std::ios::ate); std::vector<float> d(static_cast<size_t>(f.tellg()) / 4); f.seekg(0);
            f.read(reinterpret_cast<char*>(d.data()), d.size() * 4);
            r = ffmpeg::AudioMixer::mixVideoRaw(argv[2], d, argv[4]);
        } else r = ffmpeg::AudioMixer::mixVideoAudio(argv[2], argv[3], argv[4]);
        if (r.isErr()) { std::printf("FAIL %s: %s\n", cmd.c_str(), r.unwrapErr().c_str()); return 1; }
        std::printf("OK %s\n", cmd.c_str());
    } else return 2;
    return g_fail ? 1 : 0;
}
