#pragma once
#include <Geode/Geode.hpp>
namespace geode::utils::clipboard {
inline std::string last;
inline bool write(std::string const& s) { last = s; return true; }
inline std::string read() { return last; }
}
