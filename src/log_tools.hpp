#pragma once
// Helpers of the two log buttons in the settings: find the newest render log and read its end. Pure std (testable on a PC).
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

namespace logtools {
// Newest render-*.log of `dir` (names sort by time), or an empty path.
inline std::filesystem::path latestLog(const std::filesystem::path& dir) {
    std::error_code ec;
    std::filesystem::path best;
    for (auto& e : std::filesystem::directory_iterator(dir, ec)) {
        const auto n = e.path().filename().string();
        if (n.rfind("render-", 0) == 0 && e.path().extension() == ".log" && e.path() > best) best = e.path();
    }
    return best;
}

// The last `maxLines` lines of a file, at most `maxBytes` (the end is what matters: it holds the verdict). `cut` tells the text was shortened.
inline std::string tail(const std::filesystem::path& file, size_t maxLines, size_t maxBytes, bool* cut = nullptr) {
    std::ifstream f(file, std::ios::binary);
    std::vector<std::string> lines;
    for (std::string l; std::getline(f, l);) { lines.push_back(std::move(l)); if (lines.size() > maxLines * 4) lines.erase(lines.begin(), lines.begin() + static_cast<long>(lines.size() - maxLines * 2)); }
    const bool shortLines = lines.size() > maxLines;
    if (shortLines) lines.erase(lines.begin(), lines.end() - static_cast<long>(maxLines));
    std::string out;
    for (auto& l : lines) out += l + "\n";
    const bool shortBytes = out.size() > maxBytes;
    if (shortBytes) { out.erase(0, out.size() - maxBytes); out.erase(0, out.find('\n') + 1); } // do not start in the middle of a line
    if (cut) *cut = shortLines || shortBytes || f.bad();
    return out;
}
} // namespace logtools
