#pragma once
#include <metatron/core/native/builtin.hpp>
#include <bit>

namespace mttr::core {

namespace device {

template<typename T>
[[mttr::builtin, gnu::const]] auto fclamp(T x, T l, T r) noexcept -> T;
template<typename T>
[[mttr::builtin, gnu::const]] auto sclamp(T x, T l, T r) noexcept -> T;
template<typename T>
[[mttr::builtin, gnu::const]] auto uclamp(T x, T l, T r) noexcept -> T;
template<typename T>
[[mttr::builtin, gnu::const]] auto lerp(T x, T y, T a) noexcept -> T;

}

template<typename T>
auto constexpr min(T x, T y) noexcept -> T requires floating_point<T> || std::integral<T> {
    if consteval { return x < y ? x : y; }
    if constexpr (floating_point<T>) return __builtin_elementwise_minnum(x, y);
    else return __builtin_elementwise_min(x, y);
}

template<typename T>
auto constexpr max(T x, T y) noexcept -> T requires floating_point<T> || std::integral<T> {
    if consteval { return x > y ? x : y; }
    if constexpr (floating_point<T>) return __builtin_elementwise_maxnum(x, y);
    else return __builtin_elementwise_max(x, y);
}

template<typename T>
auto constexpr clamp(T x, T l, T r) noexcept -> T requires floating_point<T> || std::integral<T> {
    if constexpr (floating_point<T>) return device::fclamp(x, l, r);
    else if constexpr (std::signed_integral<T>) return device::sclamp(x, l, r);
    else return device::uclamp(x, l, r);
}

template<floating_point T>
auto constexpr lerp(T x, T y, T alpha) noexcept -> T {
    return device::lerp(x, y, alpha);
}

template<typename T>
auto constexpr log2i(T x) noexcept -> usize {
    if constexpr (sizeof(T) <= 4uz) return usize(std::bit_width(u32(x))) - 1uz;
    else return usize(std::bit_width(u64(x))) - 1uz;
}

}
