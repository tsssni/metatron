#pragma once
#include <metatron/core/infra/matrix.hpp>
#include <metatron/core/stl/chrono.hpp>
#include <cpptrace/cpptrace.hpp>
#include <atomic>
#include <format>
#include <mutex>
#include <print>
#include <string_view>

template<typename T, mttr::usize... dims>
struct std::formatter<mttr::core::matrix<T, dims...>> {
    using M = mttr::core::matrix<T, dims...>;
    auto constexpr parse(std::format_parse_context& ctx);
    auto format(mttr::core::matrix<T, dims...> const& matrix, std::format_context& ctx) const;
};

template<typename T, mttr::usize... dims>
auto constexpr std::formatter<mttr::core::matrix<T, dims...>>::parse(std::format_parse_context& ctx) { return ctx.begin(); }

template<typename T, mttr::usize... dims>
auto std::formatter<mttr::core::matrix<T, dims...>>::format(
    mttr::core::matrix<T, dims...> const& matrix,
    std::format_context& ctx
) const {
    auto constexpr size = sizeof...(dims);
    auto out = std::format_to(ctx.out(), "[");
    auto constexpr dim0 = M::dimensions[0];
    for (auto i = 0uz; i < dim0; ++i)
        out = i != 0 && size == 1
            ? std::format_to(out, ", {}", matrix[i])
            : std::format_to(out, "{}", matrix[i]);
    return std::format_to(ctx.out(), "]");
}

namespace mttr::core {

template<typename... Args>
auto print(std::format_string<Args...> format, Args&&... args) noexcept -> void {
    std::println(format, std::forward<Args>(args)...);
}

template<typename... Args>
auto abort(std::format_string<Args...> format, Args&&... args) noexcept -> void {
    std::println(format, std::forward<Args>(args)...);
    cpptrace::generate_trace().print();
    std::fflush(stdout);
    std::fflush(stderr);
    std::abort();
}

auto inline abort() noexcept {
    cpptrace::generate_trace().print();
    std::fflush(stdout);
    std::fflush(stderr);
    std::abort();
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

struct tty final {
    tty(usize total = 0) noexcept;
    ~tty() noexcept;

    auto update(std::string_view text) noexcept -> void;
    auto finish() noexcept -> void;

    template<typename... Args>
    auto operator()(std::format_string<Args...> format, Args&&... args) noexcept -> void;

private:
    std::mutex mu{};
    usize total = 0;
    usize done = 0;
    bool interactive = false;
    bool active = false;
};

template<typename... Args>
auto tty::operator()(std::format_string<Args...> format, Args&&... args) noexcept -> void {
    update(std::format(format, std::forward<Args>(args)...));
}

}
