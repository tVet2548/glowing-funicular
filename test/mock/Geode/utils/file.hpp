#pragma once
#include <Geode/Geode.hpp>
namespace geode::utils::file {
inline std::filesystem::path lastOpened;
// MOCK_NO_OPEN_FOLDER=1: a platform that cannot open a folder (Android)
inline bool openFolder(asp::fs::Path const& p) { if (std::getenv("MOCK_NO_OPEN_FOLDER")) return false; lastOpened = p.toStdPath().unwrapOr(std::filesystem::path{}); return true; }
}
