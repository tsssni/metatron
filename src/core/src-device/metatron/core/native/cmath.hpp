#pragma once

namespace mttr::core {

namespace device {

template<typename T>
[[mttr::builtin, gnu::const]] auto atanh(T x) noexcept -> T;

}

template<typename T>
auto constexpr abs(T x) noexcept -> T requires floating_point<T> || std::integral<T> {
    if constexpr (std::unsigned_integral<T>) return x;
    else return __builtin_elementwise_abs(x);
}

template<floating_point T>
auto constexpr signbit(T x) noexcept -> bool { return __builtin_signbit(x); }

template<floating_point T>
auto constexpr fmod(T x, T y) noexcept -> T { return __builtin_elementwise_fmod(x, y); }

template<floating_point T>
auto constexpr sqrt(T x) noexcept -> T { return __builtin_elementwise_sqrt(x); }

template<floating_point T>
auto constexpr pow(T x, T y) noexcept -> T { return __builtin_elementwise_pow(x, y); }

template<floating_point T>
auto constexpr cbrt(T x) noexcept -> T {
    if (x == T(0)) return T(0);
    auto y = pow(abs(x), T(1.0 / 3.0));
    return signbit(x) ? -y : y;
}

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
auto constexpr fma(T x, T y, T z) noexcept -> T { return __builtin_elementwise_fma(x, y, z); }

template<floating_point T>
auto constexpr erf(T x) noexcept -> T {
    auto a = abs(x);
    auto t = T(1) / (T(1) + T(0.3275911) * a);
    auto p = fma(t, T(1.061405429), T(-1.453152027));
    p = fma(t, p, T(1.421413741));
    p = fma(t, p, T(-0.284496736));
    p = fma(t, p, T(0.254829592));
    auto y = T(1) - p * t * exp(-a * a);
    return signbit(x) ? -y : y;
}

}
