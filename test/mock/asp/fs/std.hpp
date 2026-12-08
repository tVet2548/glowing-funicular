#pragma once
// Mock of the part of asp::fs that Geode v6 hands to mods. Like the real Path (toStdPath returns a Result) it does NOT convert to std::filesystem::path by itself:
// code that forgets the conversion (toStdPath / fromStdPath) must fail to compile in the tests too.
#include <Geode/Result.hpp>
#include <filesystem>
#include <string>
#include <string_view>
namespace asp::fs {
class Path {
    std::filesystem::path p_;
    explicit Path(std::filesystem::path p) : p_(std::move(p)) {}
public:
    Path() = default;
    Path(const char* s) : p_(s) {}
    static Path fromStdPath(const std::filesystem::path& p) { return Path(p); }
    geode::Result<std::filesystem::path> toStdPath() const { return p_; }
    Path operator/(std::string_view s) const { return Path(p_ / std::string(s)); }
    std::string string() const { return p_.string(); }
};
} // namespace asp::fs
