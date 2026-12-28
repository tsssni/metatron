#pragma once
#include <cmath>
#include <cstdlib>

namespace mttr::core {

template<typename T>
auto constexpr abs(T x) noexcept -> T requires floating_point<T> || std::integral<T> {
    if constexpr (std::same_as<T, f16>) return __builtin_fabsf16(x);
    else if constexpr (std::unsigned_integral<T>) return x;
    else return std::abs(x);
}

template<floating_point T>
auto constexpr signbit(T x) noexcept -> bool {
    if constexpr (std::same_as<T, f16>) return __builtin_signbit(x);
    else return std::signbit(x);
}

template<floating_point T>
auto constexpr fmod(T x, T y) noexcept -> T {
    if constexpr (std::same_as<T, f16>) return __builtin_elementwise_fmod(x, y);
    else return std::fmod(x, y);
}

template<floating_point T>
auto constexpr sqrt(T x) noexcept -> T {
    if constexpr (std::same_as<T, f16>) return __builtin_elementwise_sqrt(x);
    else return std::sqrt(x);
}

template<floating_point T>
auto constexpr cbrt(T x) noexcept -> T {
    if constexpr (std::same_as<T, f16>) return f16(std::cbrt(f32(x)));
    else return std::cbrt(x);
}

template<floating_point T>
auto constexpr pow(T x, T y) noexcept -> T {
    if constexpr (std::same_as<T, f16>) return __builtin_elementwise_pow(x, y);
    else return std::pow(x, y);
}

template<floating_point T>
auto constexpr exp(T x) noexcept -> T {
    if constexpr (std::same_as<T, f16>) return __builtin_elementwise_exp(x);
    else return std::exp(x);
}

template<floating_point T>
auto constexpr log(T x) noexcept -> T {
    if constexpr (std::same_as<T, f16>) return __builtin_elementwise_log(x);
    else return std::log(x);
}

template<floating_point T>
auto constexpr log2(T x) noexcept -> T {
    if constexpr (std::same_as<T, f16>) return __builtin_elementwise_log2(x);
    else return std::log2(x);
}

template<floating_point T>
auto constexpr sin(T x) noexcept -> T {
    if constexpr (std::same_as<T, f16>) return __builtin_elementwise_sin(x);
    else return std::sin(x);
}

template<floating_point T>
auto constexpr cos(T x) noexcept -> T {
    if constexpr (std::same_as<T, f16>) return __builtin_elementwise_cos(x);
    else return std::cos(x);
}

template<floating_point T>
auto constexpr cosh(T x) noexcept -> T {
    if constexpr (std::same_as<T, f16>) return __builtin_elementwise_cosh(x);
    else return std::cosh(x);
}

template<floating_point T>
auto constexpr asin(T x) noexcept -> T {
    if constexpr (std::same_as<T, f16>) return __builtin_elementwise_asin(x);
    else return std::asin(x);
}

template<floating_point T>
auto constexpr acos(T x) noexcept -> T {
    if constexpr (std::same_as<T, f16>) return __builtin_elementwise_acos(x);
    else return std::acos(x);
}

template<floating_point T>
auto constexpr atan2(T y, T x) noexcept -> T {
    if constexpr (std::same_as<T, f16>) return __builtin_elementwise_atan2(y, x);
    else return std::atan2(y, x);
}

template<floating_point T>
auto constexpr atanh(T x) noexcept -> T {
    if constexpr (std::same_as<T, f16>) return f16(std::atanh(f32(x)));
    else return std::atanh(x);
}

template<floating_point T>
auto constexpr floor(T x) noexcept -> T {
    if constexpr (std::same_as<T, f16>) return __builtin_elementwise_floor(x);
    else return std::floor(x);
}

template<floating_point T>
auto constexpr ceil(T x) noexcept -> T {
    if constexpr (std::same_as<T, f16>) return __builtin_elementwise_ceil(x);
    else return std::ceil(x);
}

template<floating_point T>
auto constexpr round(T x) noexcept -> T {
    if constexpr (std::same_as<T, f16>) return __builtin_elementwise_round(x);
    else return std::round(x);
}

template<floating_point T>
auto constexpr erf(T x) noexcept -> T {
    if constexpr (std::same_as<T, f16>) return f16(std::erf(f32(x)));
    else return std::erf(x);
}

template<floating_point T>
auto constexpr fma(T x, T y, T z) noexcept -> T {
    if constexpr (std::same_as<T, f16>) return __builtin_elementwise_fma(x, y, z);
    else return std::fma(x, y, z);
}

}
