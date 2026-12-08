// Drives src/main.cpp and src/settings_ui.cpp (the Geode glue) through the vtable and the settings events exactly like a
// recorder mod / the settings window does, against a mock Geode and the real Recorder/AudioMixer.
//   e2e <scenario> <dir> <audio.raw> <audio.wav>
//   raw wav silent fail nomix badversion double nodelete-stop crashmid hwfallback probe two welcome ui warn
#include <chrono>
#include <cstdio>
#include <fstream>
#include <thread>
#include "frames.hpp"
#include "events.hpp"
#include <Geode/Geode.hpp>
#include <Geode/loader/SettingV3.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/utils/file.hpp>
#include <Geode/utils/general.hpp>
using namespace ffmpeg::events::impl;
namespace fs = std::filesystem;

int main(int argc, char** argv) {
    if (argc < 5) return 2;
    const std::string sc = argv[1]; const fs::path dir = argv[2], raw = argv[3], wav = argv[4];
    if (sc == "ui") { // the settings window
        geode::IntSettingNodeV3 queue("queue-frames"), keep("log-keep"); // advanced / normal int row
        geode::BoolSettingNodeV3 verbose("verbose-ffmpeg-log");          // advanced bool row
        geode::Loader::get()->runMainThreadQueue();                      // one game frame later
        auto red = [](geode::SettingNodeV3& n) { return n.bg.r == 130 && n.bg.g == 20 && n.bg.b == 20 && n.label.color.r == 255 && n.label.color.g == 120; };
        std::printf("rows: advanced int red=%d, advanced bool red=%d, normal row untouched=%d\n", red(queue), red(verbose), keep.bg.r == 0 && keep.label.color.g == 255);
        queue.label.setColor({17, 221, 0}); // Geode turns the name green while a value is edited
        geode::SettingNodeValueChangeEventV3(geode::Mod::get(), "queue-frames").send(&queue, true);
        geode::Loader::get()->runMainThreadQueue();
        std::printf("after an edit: red again=%d\n", red(queue));
        auto* m = geode::Mod::get();
        m->setSettingValue<int64_t>("audio-offset-ms", 500); m->setSettingValue<bool>("render-log", false); m->setSettingValue<std::string>("profile", "High-end"); m->setSettingValue<int64_t>("queue-frames", 9);
        const bool other = geode::ButtonSettingPressedEventV3(m, "actions").send(std::string_view("some-other-button"));
        const bool reset = geode::ButtonSettingPressedEventV3(m, "actions").send(std::string_view("reset-defaults"));
        std::printf("other button handled=%d reset handled=%d offset=%lld renderlog=%d profile=%s queue=%lld toast='%s'\n", other, reset, (long long)m->getSettingValue<int64_t>("audio-offset-ms"),
                    (int)m->getSettingValue<bool>("render-log"), m->getSettingValue<std::string>("profile").c_str(), (long long)m->getSettingValue<int64_t>("queue-frames"), geode::Notification::lastText.c_str());
        return 0;
    }
    if (sc == "logs") { // the two log buttons of the settings window; `dir` is the save dir
        auto* m = geode::Mod::get(); auto press = [&](const char* b) { return geode::ButtonSettingPressedEventV3(m, "log-tools").send(std::string_view(b)); };
        namespace clip = geode::utils::clipboard;
        std::printf("unknown button handled=%d\n", press("nope"));
        press("copy-last-log"); std::printf("no log yet: toast='%s' clipboard='%s'\n", geode::Notification::lastText.c_str(), clip::last.c_str());
        fs::create_directories(dir / "render-logs"); { std::ofstream f(dir / "render-logs" / "render-20260101-000000-001.log"); for (int i = 1; i <= 300; ++i) f << "log line " << i << "\n"; }
        press("copy-last-log"); std::printf("copied: toast='%s' clipboard_has_end=%d clipboard_has_start=%d clipboard_head='%s'\n", geode::Notification::lastText.c_str(),
            (int)(clip::last.find("log line 300") != std::string::npos), (int)(clip::last.find("log line 1\n") != std::string::npos), clip::last.substr(0, 25).c_str());
        clip::last.clear(); geode::Notification::lastText.clear();
        press("open-log-folder"); std::printf("desktop: folder=%s clipboard_empty=%d\n", geode::utils::file::lastOpened.filename().string().c_str(), (int)clip::last.empty());
        return 0;
    }
    if (sc == "presets") { // apply / export / import; MOCK_PRESET picks the dropdown
        auto* m = geode::Mod::get(); auto press = [&](const char* b) { return geode::ButtonSettingPressedEventV3(m, "presets").send(std::string_view(b)); };
        namespace clip = geode::utils::clipboard; auto toast = [] { return geode::Notification::lastText; };
        press("apply-preset");
        std::printf("applied: queue=%lld mem=%lld profile=%s async=%s keep=%lld offset=%lld toast='%s'\n", (long long)m->getSettingValue<int64_t>("queue-frames"), (long long)m->getSettingValue<int64_t>("queue-memory-mb"),
                    m->getSettingValue<std::string>("profile").c_str(), m->getSettingValue<std::string>("async-encode").c_str(), (long long)m->getSettingValue<int64_t>("log-keep"), (long long)m->getSettingValue<int64_t>("audio-offset-ms"), toast().c_str());
        m->setSettingValue<int64_t>("audio-offset-ms", 120); press("export-settings");
        std::printf("export: has_offset=%d has_queue=%d toast='%s'\n", (int)(clip::last.find("\"audio-offset-ms\": 120") != std::string::npos), (int)(clip::last.find("\"queue-frames\": 2") != std::string::npos), toast().c_str());
        const std::string good = clip::last;
        m->setSettingValue<int64_t>("audio-offset-ms", -50); m->setSettingValue<int64_t>("queue-frames", 7);
        clip::last = "{\"queue-frames\": 3, \"no-such-setting\": 1}"; press("import-settings");
        std::printf("bad import: queue=%lld toast='%s'\n", (long long)m->getSettingValue<int64_t>("queue-frames"), toast().c_str());
        clip::last = "this is not json"; press("import-settings");
        std::printf("garbage import: queue=%lld toast='%s'\n", (long long)m->getSettingValue<int64_t>("queue-frames"), toast().c_str());
        clip::last = good; press("import-settings");
        std::printf("good import: queue=%lld offset=%lld toast='%s'\n", (long long)m->getSettingValue<int64_t>("queue-frames"), (long long)m->getSettingValue<int64_t>("audio-offset-ms"), toast().c_str());
        std::printf("unknown button handled=%d\n", press("nope"));
        return 0;
    }
    if (sc == "bench") { // the benchmark button (shrunk to 640x360, 30 frames by -DFFMPEG_BENCH_*); `dir` is the save dir
        auto* m = geode::Mod::get(); auto press = [&] { return geode::ButtonSettingPressedEventV3(m, "benchmark").send(std::string_view("run-benchmark")); };
        std::printf("unknown button handled=%d\n", (int)geode::ButtonSettingPressedEventV3(m, "benchmark").send(std::string_view("nope")));
        fs::create_directories(dir / "render-logs"); { std::ofstream(dir / "render-logs" / ".render-in-progress") << "x\n"; }
        press(); std::printf("during a render: toast='%s'\n", geode::Notification::lastText.c_str());
        fs::remove(dir / "render-logs" / ".render-in-progress");
        press(); std::printf("started: toast='%s'\n", geode::Notification::lastText.c_str());
        press(); std::printf("again: toast='%s'\n", geode::Notification::lastText.c_str());
        for (int i = 0; i < 1200; ++i) { geode::Loader::get()->runMainThreadQueue(); if (geode::Notification::lastText.find("benchmark:") != std::string::npos) break; std::this_thread::sleep_for(std::chrono::milliseconds(50)); }
        std::printf("result: toast='%s' leftover_file=%d\n", geode::Notification::lastText.c_str(), (int)fs::exists(dir / "benchmark.mp4"));
        return 0;
    }
    if (sc == "welcome") { geode::Loader::get()->runMainThreadQueue(); std::printf("toast='%s'\n", geode::Notification::lastText.c_str()); return 0; } // first start after the install
    VTable vt;
    const bool ok = FetchVTableEvent().send(vt, sc == "badversion" ? VTABLE_VERSION + 1 : VTABLE_VERSION); // what a consumer's getVTable() does
    if (sc == "badversion") { std::printf("send=%d createRecorder=%p\n", ok, reinterpret_cast<void*>(vt.createRecorder)); return 0; }
    if (!ok) { std::puts("vtable not provided"); return 1; }

    const fs::path vid = dir / "vid.mp4", fin = dir / "final.mp4";
    if (sc == "probe") { void* p = vt.createRecorder(); vt.deleteRecorder(p); std::puts("probe recorder created and dropped"); return 0; } // Echo does this before a render
    void* r = vt.createRecorder();
    ffmpeg::RenderSettings s; s.m_codec = "libx264"; s.m_width = 320; s.m_height = 240; s.m_fps = 30; s.m_bitrate = 4000000; s.m_outputFile = vid;
    if (sc == "hwfallback") s.m_hardwareAccelerationType = ffmpeg::HardwareAccelerationType::CUDA;
    auto init = vt.initRecorder(r, s);
    if (init.isErr()) { std::printf("init failed: %s\n", init.unwrapErr().c_str()); return 1; }
    if (sc == "two") { // two recorders at once: each one reports its own numbers
        void* r2 = vt.createRecorder(); ffmpeg::RenderSettings s2 = s; s2.m_outputFile = dir / "vid2.mp4";
        if (vt.initRecorder(r2, s2).isErr()) { std::puts("init2 failed"); return 1; }
        for (int i = 0; i < 10; ++i) vt.writeFrame(r, frame(320, 240, i));
        for (int i = 0; i < 20; ++i) vt.writeFrame(r2, frame(320, 240, i));
        vt.stopRecorder(r2); vt.stopRecorder(r); vt.deleteRecorder(r2); vt.deleteRecorder(r);
        std::puts("two done"); return 0;
    }
    if (sc == "double") { auto again = vt.initRecorder(r, s); std::printf("second init: %s\n", again.isErr() ? again.unwrapErr().c_str() : "ok"); }
    for (int i = 0; i < 45; ++i) {
        vt.writeFrame(r, frame(320, 240, i));
        if (sc == "crashmid" && i == 20) std::_Exit(1); // the game dies in the middle of a render
    }
    geode::log::emit(geode::Loader::get()->getAllMods()[1], geode::Severity::Warning, "Rendering (audio capture check)"); // from decks.echo
    static geode::Mod other{"some.other-mod"};
    geode::log::emit(&other, geode::Severity::Info, "unrelated chatter");
    geode::log::emit(&other, geode::Severity::Warning, "other mod warning");
    if (sc == "nodelete-stop") { vt.deleteRecorder(r); std::puts("deleted without stop"); return 0; } // the file must still be finished
    vt.stopRecorder(r);
    vt.stopRecorder(r); // second stop must be harmless
    if (sc == "wav") std::ofstream(dir / "vid.audio.wav") << "x"; // a leftover a recorder might keep

    geode::Result<> res = geode::Ok();
    if (sc == "raw" || sc == "silent" || sc == "fail" || sc == "hwfallback" || sc.rfind("finalcheck", 0) == 0) {
        std::ifstream f(raw, std::ios::binary | std::ios::ate); std::vector<float> d(static_cast<size_t>(f.tellg()) / 4); f.seekg(0);
        f.read(reinterpret_cast<char*>(d.data()), d.size() * 4);
        if (sc == "silent") std::fill(d.begin(), d.end(), 0.f);
        res = vt.mixVideoRaw(vid, d, sc == "fail" ? dir / "missing" / "final.mp4" : fin);
    } else if (sc == "wav") res = vt.mixVideoAudio(vid, wav, fin);
    else if (sc == "nomix") std::this_thread::sleep_for(std::chrono::seconds(3)); // let the watchdog fire
    if (sc == "finalcheck-moved") fs::rename(fin, vid); // what Echo does after the call
    if (sc.rfind("finalcheck", 0) == 0) std::this_thread::sleep_for(std::chrono::seconds(3)); // FFMPEG_FINALCHECK_SECONDS=1 in the test build
    vt.deleteRecorder(r);
    geode::Loader::get()->runMainThreadQueue(); // the toasts that were queued for the game's main thread
    std::printf("mix=%s\ntoast='%s'\n", res.isErr() ? res.unwrapErr().c_str() : "ok", geode::Notification::lastText.c_str());
    return 0;
}
