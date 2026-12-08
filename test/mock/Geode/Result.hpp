// Stand-in for geode::Result (only what this project uses). The real SDK is not needed to run the PC tests.
#pragma once
#include <string>
#include <optional>
#include <type_traits>
#include <utility>
namespace geode {
struct ErrTag { std::string e; };
struct OkVoid {};
inline ErrTag Err(std::string s) { return {std::move(s)}; }
inline OkVoid Ok() { return {}; }
template <class T = void> class Result {
    std::string e; bool ok; std::optional<std::conditional_t<std::is_void_v<T>, int, T>> v;
public:
    template <class U = T, class = std::enable_if_t<!std::is_void_v<U>>> Result(U x) : ok(true), v(std::move(x)) {}
    template <class U = T, class = std::enable_if_t<!std::is_void_v<U>>> U unwrapOr(U d) const { return ok ? *v : d; }
    Result(OkVoid) : ok(true) {}
    Result(ErrTag t) : e(std::move(t.e)), ok(false) {}
    bool isErr() const { return !ok; }
    bool isOk() const { return ok; }
    std::string unwrapErr() const { return e; }
};
}
