#pragma once
#include <metatron/core/native/builtin.hpp>
#include <bit>

namespace mttr::core {

namespace device::atomic {

[[mttr::builtin]] auto fence(u32 order) noexcept -> void;
template<typename T>
[[mttr::builtin]] auto load(T const* dst, u32 order) noexcept -> T;
template<typename T>
[[mttr::builtin]] auto store(T* dst, T value, u32 order) noexcept -> void;
template<typename T>
[[mttr::builtin]] auto exchange(T* dst, T value, u32 order) noexcept -> T;
template<typename T>
[[mttr::builtin]] auto cas(T* dst, T expected, T desired, u32 order) noexcept -> T;
template<typename T>
[[mttr::builtin]] auto fadd(T* dst, T value, u32 order) noexcept -> T;
template<typename T>
[[mttr::builtin]] auto iadd(T* dst, T value, u32 order) noexcept -> T;
template<typename T>
[[mttr::builtin]] auto smin(T* dst, T value) noexcept -> T;
template<typename T>
[[mttr::builtin]] auto umin(T* dst, T value) noexcept -> T;
template<typename T>
[[mttr::builtin]] auto smax(T* dst, T value) noexcept -> T;
template<typename T>
[[mttr::builtin]] auto umax(T* dst, T value) noexcept -> T;

template<typename T>
auto fmin(T* dst, T value) noexcept -> T {
    using U = std::conditional_t<sizeof(T) == 4, u32, u64>;
    auto* p = (U*)dst;
    auto cur = load(p, u32(std::memory_order::relaxed));
    while (value < std::bit_cast<T>(cur)) {
        auto prev = cas(p, cur, std::bit_cast<U>(value), u32(std::memory_order::relaxed));
        if (prev == cur) break;
        cur = prev;
    }
    return std::bit_cast<T>(cur);
}

template<typename T>
auto fmax(T* dst, T value) noexcept -> T {
    using U = std::conditional_t<sizeof(T) == 4, u32, u64>;
    auto* p = (U*)dst;
    auto cur = load(p, u32(std::memory_order::relaxed));
    while (value > std::bit_cast<T>(cur)) {
        auto prev = cas(p, cur, std::bit_cast<U>(value), u32(std::memory_order::relaxed));
        if (prev == cur) break;
        cur = prev;
    }
    return std::bit_cast<T>(cur);
}

}

namespace atomic {

auto inline fence(std::memory_order o) noexcept -> void {
    if (o != std::memory_order::relaxed) device::atomic::fence(u32(o));
}

template<typename T>
auto load(T const& dst, std::memory_order o) noexcept -> T { return device::atomic::load(&dst, u32(o)); }

template<typename T>
auto store(T& dst, T value, std::memory_order o) noexcept -> void { device::atomic::store(&dst, value, u32(o)); }

template<typename T>
auto exchange(T& dst, T value, std::memory_order o) noexcept -> T { return device::atomic::exchange(&dst, value, u32(o)); }

template<std::integral T>
auto compare_exchange(T& dst, T expected, T desired, std::memory_order o) noexcept -> T {
    return device::atomic::cas(&dst, expected, desired, u32(o));
}

template<typename T>
auto add(T& dst, T value, std::memory_order o) noexcept -> T {
    if constexpr (floating_point<T>) return device::atomic::fadd(&dst, value, u32(o));
    else return device::atomic::iadd(&dst, value, u32(o));
}

template<typename T>
auto min(T& dst, T value) noexcept -> T {
    if constexpr (floating_point<T>) return device::atomic::fmin(&dst, value);
    else if constexpr (std::signed_integral<T>) return device::atomic::smin(&dst, value);
    else return device::atomic::umin(&dst, value);
}

template<typename T>
auto max(T& dst, T value) noexcept -> T {
    if constexpr (floating_point<T>) return device::atomic::fmax(&dst, value);
    else if constexpr (std::signed_integral<T>) return device::atomic::smax(&dst, value);
    else return device::atomic::umax(&dst, value);
}

}

}
