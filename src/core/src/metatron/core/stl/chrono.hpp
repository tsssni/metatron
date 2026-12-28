#pragma once
#include <metatron/core/infra/type.hpp>
#include <atomic>
#include <chrono>

namespace mttr::core {

using nanoseconds = std::ratio<1, 1000000000>;
using microseconds = std::ratio<1, 1000000>;
using milliseconds = std::ratio<1, 1000>;
using seconds = std::ratio<1, 1>;
using minutes = std::ratio<60, 1>;
using hours = std::ratio<3600, 1>;
using days = std::ratio<86400, 1>;

struct timer final {
    template<typename T, typename... Rs>
    auto ts() noexcept;
    template<typename T, typename R>
    auto t() noexcept;

private:
    std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
};

template<typename T, typename... Rs>
auto timer::ts() noexcept {
    using namespace std::chrono;
    auto now = steady_clock::now();
    return std::make_tuple(duration_cast<duration<T, Rs>>(now - start).count()...);
}

template<typename T, typename R>
auto timer::t() noexcept {
    auto [t] = ts<T, R>();
    return t;
}

struct progress final {
    progress(usize total) noexcept;
    auto operator+(usize size) noexcept -> void;
    auto operator++() noexcept -> void;
    auto operator~() noexcept -> void;

private:
    std::atomic<usize> atomic_count{};
    std::atomic<usize> atomic_percent{};
    core::timer timer;
    usize total;
};

}
