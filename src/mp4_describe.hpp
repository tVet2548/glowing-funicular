#pragma once
#include <filesystem>
#include <string>

namespace mp4 {
// Human-readable track summary of an MP4 (for the render log). Never throws; problems are described in the text.
std::string describe(const std::filesystem::path& file);
}
