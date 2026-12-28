#pragma once

namespace mttr::core {

namespace device {

template<typename T>
[[mttr::builtin, gnu::const]] auto signbit(T x) noexcept -> bool;
template<typename T>
[[mttr::builtin, gnu::const]] auto cbrt(T x) noexcept -> T;
template<typename T>
[[mttr::builtin, gnu::const]] auto atanh(T x) noexcept -> T;
template<typename T>
[[mttr::builtin, gnu::const]] auto erf(T x) noexcept -> T;

}

template<typename T>
auto constexpr abs(T x) noexcept -> T requires floating_point<T> || std::integral<T> {
    if constexpr (std::unsigned_integral<T>) return x;
    else return __builtin_elementwise_abs(x);
}

template<floating_point T>
auto constexpr signbit(T x) noexcept -> bool { return device::signbit(x); }

template<floating_point T>
auto constexpr fmod(T x, T y) noexcept -> T { return __builtin_elementwise_fmod(x, y); }

template<floating_point T>
auto constexpr sqrt(T x) noexcept -> T { return __builtin_elementwise_sqrt(x); }

template<floating_point T>
auto constexpr pow(T x, T y) noexcept -> T { return __builtin_elementwise_pow(x, y); }

template<floating_point T>
auto constexpr cbrt(T x) noexcept -> T { return device::cbrt(x); }

template<floating_point T>
auto constexpr exp(T x) noexcept -> T { return __builtin_elementwise_exp(x); }

template<floating_point T>
auto constexpr log(T x) noexcept -> T { return __builtin_elementwise_log(x); }

template<floating_point T>
auto constexpr log2(T x) noexcept -> T { return __builtin_elementwise_log2(x); }

template<floating_point T>
auto constexpr sin(T x) noexcept -> T { return __builtin_elementwise_sin(x); }

template<floating_point T>
auto constexpr cos(T x) noexcept -> T { return __builtin_elementwise_cos(x); }

template<floating_point T>
auto constexpr cosh(T x) noexcept -> T { return __builtin_elementwise_cosh(x); }

template<floating_point T>
auto constexpr asin(T x) noexcept -> T { return __builtin_elementwise_asin(x); }

template<floating_point T>
auto constexpr acos(T x) noexcept -> T { return __builtin_elementwise_acos(x); }

template<floating_point T>
auto constexpr atan2(T y, T x) noexcept -> T { return __builtin_elementwise_atan2(y, x); }

template<floating_point T>
auto constexpr atanh(T x) noexcept -> T { return device::atanh(x); }

template<floating_point T>
auto constexpr floor(T x) noexcept -> T { return __builtin_elementwise_floor(x); }

template<floating_point T>
auto constexpr ceil(T x) noexcept -> T { return __builtin_elementwise_ceil(x); }

template<floating_point T>
auto constexpr round(T x) noexcept -> T { return __builtin_elementwise_round(x); }

template<floating_point T>
auto constexpr erf(T x) noexcept -> T { return device::erf(x); }

template<floating_point T>
auto constexpr fma(T x, T y, T z) noexcept -> T { return __builtin_elementwise_fma(x, y, z); }

}
