#pragma once
// Shared by main.cpp (entry point, log mirroring), session.cpp (render session, log, watchdog) and vtable.cpp (what recorder mods call).
// Split out of the former 450-line main.cpp; behaviour is unchanged.
#include <Geode/Geode.hpp>
#include <Geode/ui/Notification.hpp>
#include <asp/fs/std.hpp>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <string>

#include "render_log.hpp"

namespace glue {
// Geode v6 hands out asp::fs::Path (std::filesystem is gone from its API). This mod and its public ABI stay on std::filesystem::path:
// the conversion happens here, once (toStdPath returns a Result).
inline std::filesystem::path saveDir() { return geode::Mod::get()->getSaveDir().toStdPath().unwrapOr(std::filesystem::path{}); } // shortcut: toStdPath fails only on unconvertible paths, empty = cwd; upgrade if that ever shows up
// Echo, XdBot and Eclipse look for EXACTLY this id (Loader::isModLoaded) and refuse to render when it is missing.
inline constexpr const char* kApiModId = "eclipse.ffmpeg-api";

extern std::atomic<uint64_t> g_session; // counts renders; the watchdog only speaks for the session it was armed in
extern std::atomic<bool> g_mixSeen;     // audio was handed over in this session
extern std::atomic<int> g_ffLevel;      // FFmpeg log level
extern std::atomic<int> g_mirror;       // 0 recorder mods + warnings, 1 all mods, 2 off

RenderLog& RL();
int64_t nowMs();
void notify(std::string text, geode::NotificationIcon icon, float seconds = 6.f); // one toast on the main thread
std::string shortened(const std::string& s, size_t n = 140);

bool renderInProgress(); // a render has started and not finished (the crash marker exists)
void setMarker();
void clearMarker();
void reportInterruptedRender();
void applySettings();
void beginSession();

std::string fileLine(const std::filesystem::path& p);
std::string fileReport(const std::filesystem::path& p);
std::string siblings(std::initializer_list<std::filesystem::path> paths);
void watchdog(uint64_t session, std::filesystem::path out);
} // namespace glue
