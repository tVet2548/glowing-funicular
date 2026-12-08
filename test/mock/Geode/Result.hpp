// Stand-in for geode::Result (only what this project uses). The real SDK is not needed to run the PC tests.
#pragma once
#include <string>
#include <utility>
namespace geode {
struct ErrTag { std::string e; };
struct OkVoid {};
inline ErrTag Err(std::string s) { return {std::move(s)}; }
inline OkVoid Ok() { return {}; }
template <class T = void> class Result {
    std::string e; bool ok;
public:
    Result(OkVoid) : ok(true) {}
    Result(ErrTag t) : e(std::move(t.e)), ok(false) {}
    bool isErr() const { return !ok; }
    bool isOk() const { return ok; }
    std::string unwrapErr() const { return e; }
};
}
