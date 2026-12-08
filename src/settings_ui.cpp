// Settings window: advanced rows (settings::Def::danger) are red, and the "reset" button restores every default.
#include <Geode/Geode.hpp>
#include <atomic>
#include <thread>
#include <type_traits>
#include <Geode/loader/SettingV3.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/utils/file.hpp>
#include <Geode/utils/general.hpp>

#include "benchmark.hpp"
#include "glue.hpp"
#include "log_tools.hpp"
#include "presets.hpp"
#include "settings_defs.hpp"

using namespace geode::prelude;
using glue::saveDir;
namespace fs = std::filesystem;

namespace {
void paint(SettingNodeV3* node) {
    node->setDefaultBGColor({130, 20, 20, 120});
    node->getNameLabel()->setColor({255, 120, 120}); // Geode turns it white/green again on every edit, the row stays red
}

// DO NOT paint inside the event. SettingNodeSizeChangeEventV3 is sent from SettingNodeV3::init, while IntSettingNodeV3 &
// co. haven't built a damn thing yet, and setDefaultBGColor() calls the VIRTUAL updateState(), which walks straight into
// controls that don't exist: SIGSEGV at 0x0 the moment anybody taps the gear (crash logs 2026-11-08). One frame later the
// node is finished. Ref keeps it alive until then.
void paintNextFrame(SettingNodeV3* node) {
    Loader::get()->queueInMainThread([node = Ref<SettingNodeV3>(node)] { paint(node.data()); });
}

void resetAll() {
    auto* m = Mod::get();
    for (auto& d : settings::kDefs) {
        if (d.kind == 'b') m->setSettingValue<bool>(d.key, d.b);
        else if (d.kind == 'i') m->setSettingValue<int64_t>(d.key, static_cast<int64_t>(d.i));
        else m->setSettingValue<std::string>(d.key, std::string(d.s));
    }
    Notification::create("FFmpeg API Extended: all settings reset (reopen this window to see them)", NotificationIcon::Success)->show();
}

// Log buttons. The text goes to the clipboard so it can be pasted into a bug report; a phone has no file manager worth opening.
fs::path logDir() { return saveDir() / "render-logs"; }

void copyLatestLog() {
    const auto file = logtools::latestLog(logDir());
    if (file.empty()) { Notification::create("FFmpeg API Extended: no render log yet. Render something first.", NotificationIcon::Warning)->show(); return; }
    bool cut = false;
    const auto text = logtools::tail(file, 200, 60000, &cut);
    utils::clipboard::write("FFmpeg API Extended log: " + file.string() + (cut ? "\n(end of the file)\n\n" : "\n\n") + text);
    Notification::create("FFmpeg API Extended: end of " + file.filename().string() + " copied to the clipboard", NotificationIcon::Success)->show();
}

void openLogFolder() {
    std::error_code ec;
    fs::create_directories(logDir(), ec);
    const auto succeeded = [](auto const& v) { // Geode versions differ in what openFolder returns (bool or Result)
        if constexpr (std::is_same_v<std::decay_t<decltype(v)>, bool>) return v; else return v.isOk();
    };
    if (succeeded(utils::file::openFolder(asp::fs::Path::fromStdPath(logDir())))) return;
    copyLatestLog(); // Android and friends: cannot open a folder, hand over the log itself
}

// Presets: flat JSON of settings (presets.hpp). Applying writes the values like the settings window does; every render reads them fresh.
void applyEntries(const presets::Entries& e) {
    auto* m = Mod::get();
    for (auto& [k, v] : e) {
        if (v.kind == 'b') m->setSettingValue<bool>(k, v.b);
        else if (v.kind == 'i') m->setSettingValue<int64_t>(k, static_cast<int64_t>(v.i));
        else m->setSettingValue<std::string>(k, v.s);
    }
}

void toast(std::string text, NotificationIcon icon) { Notification::create("FFmpeg API Extended: " + text, icon)->show(); }

void applySelectedPreset() {
    const auto name = Mod::get()->getSettingValue<std::string>("preset");
    const auto* p = presets::find(name);
    presets::Entries e; std::string err;
    if (!p || !presets::parse(p->json, e, err) || !presets::validate(e, err)) { toast("unknown preset '" + name + "'", NotificationIcon::Error); return; }
    applyEntries(e);
    toast("preset '" + name + "' applied (" + std::to_string(e.size()) + " settings). Reopen this window to see them.", NotificationIcon::Success);
}

void exportSettings() {
    presets::Entries e;
    auto* m = Mod::get();
    for (auto& d : settings::kDefs) {
        presets::Value v; v.kind = d.kind;
        if (d.kind == 'b') v.b = m->getSettingValue<bool>(d.key);
        else if (d.kind == 'i') v.i = m->getSettingValue<int64_t>(d.key);
        else v.s = m->getSettingValue<std::string>(d.key);
        e.emplace_back(d.key, std::move(v));
    }
    utils::clipboard::write(presets::toJson(e));
    toast("all settings copied to the clipboard as JSON", NotificationIcon::Success);
}

void importSettings() {
    presets::Entries e; std::string err;
    if (!presets::parse(utils::clipboard::read(), e, err) || !presets::validate(e, err)) { toast("nothing applied: " + err, NotificationIcon::Error); return; }
    applyEntries(e);
    toast(std::to_string(e.size()) + " settings applied from the clipboard. Reopen this window to see them.", NotificationIcon::Success);
}

// Benchmark: a worker thread, one at a time, never during a render. The frame count/size can be shrunk for the tests.
#ifndef FFMPEG_BENCH_W
#define FFMPEG_BENCH_W 1920
#define FFMPEG_BENCH_H 1080
#define FFMPEG_BENCH_FRAMES 120
#endif
std::atomic<bool> g_benchBusy{false};

void runBenchmark() {
    if (glue::renderInProgress()) { toast("benchmark refused: a render is in progress", NotificationIcon::Warning); return; }
    if (g_benchBusy.exchange(true)) { toast("benchmark is already running", NotificationIcon::Warning); return; }
    bench::Params p;
    p.width = FFMPEG_BENCH_W; p.height = FFMPEG_BENCH_H; p.frames = FFMPEG_BENCH_FRAMES;
    std::error_code ec;
    fs::create_directories(saveDir(), ec);
    p.file = saveDir() / "benchmark.mp4";
    toast("benchmark started, the result comes as a message", NotificationIcon::Loading);
    std::thread([p] {
        const auto r = bench::run(p);
        std::error_code e;
        fs::remove(p.file, e);
        glue::notify("FFmpeg API Extended: " + bench::summary(r, p.fps), r.ok ? NotificationIcon::Success : NotificationIcon::Error, 12.f);
        g_benchBusy = false;
    }).detach();
}
} // namespace

$on_mod(Loaded) {
    for (auto& d : settings::kDefs) {
        if (!d.danger) continue;
        SettingNodeSizeChangeEventV3(Mod::get(), d.key).listen([](SettingNodeV3* n) { paintNextFrame(n); return false; }).leak();
        SettingNodeValueChangeEventV3(Mod::get(), d.key).listen([](SettingNodeV3* n, bool) { paintNextFrame(n); return false; }).leak();
    }
    ButtonSettingPressedEventV3(Mod::get(), "benchmark").listen([](std::string_view button) {
        if (button != "run-benchmark") return false;
        runBenchmark();
        return true;
    }).leak();
    ButtonSettingPressedEventV3(Mod::get(), "presets").listen([](std::string_view button) {
        if (button == "apply-preset") applySelectedPreset();
        else if (button == "export-settings") exportSettings();
        else if (button == "import-settings") importSettings();
        else return false;
        return true;
    }).leak();
    ButtonSettingPressedEventV3(Mod::get(), "log-tools").listen([](std::string_view button) {
        if (button == "open-log-folder") openLogFolder();
        else if (button == "copy-last-log") copyLatestLog();
        else return false;
        return true;
    }).leak();
    ButtonSettingPressedEventV3(Mod::get(), "actions").listen([](std::string_view button) {
        if (button != "reset-defaults") return false;
        resetAll();
        return true;
    }).leak();
}
