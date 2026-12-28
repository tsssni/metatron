#pragma once
#include <metatron/core/infra/bit.hpp>
#include <metatron/core/infra/cmath.hpp>
#include <metatron/core/infra/type.hpp>
#include <metatron/core/math/constant.hpp>
#include <metatron/core/stl/concept.hpp>

namespace mttr::core {

template<typename T>
auto constexpr min(T x) noexcept -> T requires floating_point<T> || std::integral<T> { return x; }

template<typename T>
auto constexpr min(T x, T y) noexcept -> T requires floating_point<T> || std::integral<T>;

template<typename T, typename... Ts>
auto constexpr min(T x, T y, Ts... xs) noexcept -> T requires((floating_point<T> || std::integral<T>) && sizeof...(xs) >= 1 && (std::same_as<T, Ts> && ...)) {
    return min(min(x, y), xs...);
}

template<typename T>
auto constexpr max(T x) noexcept -> T requires floating_point<T> || std::integral<T> { return x; }

template<typename T>
auto constexpr max(T x, T y) noexcept -> T requires floating_point<T> || std::integral<T>;

template<typename T, typename... Ts>
auto constexpr max(T x, T y, Ts... xs) noexcept -> T requires((floating_point<T> || std::integral<T>) && sizeof...(xs) >= 1 && (std::same_as<T, Ts> && ...)) {
    return max(max(x, y), xs...);
}

template<typename T>
auto constexpr clamp(T x, T l, T r) noexcept -> T requires floating_point<T> || std::integral<T>;

template<floating_point T>
auto constexpr lerp(T x, T y, T alpha) noexcept -> T;

template<typename T>
auto constexpr log2i(T x) noexcept -> usize;

template<floating_point T>
auto constexpr isvalid(T x) noexcept -> bool {
    return abs(x) < high<T>;
}

template<bool open = false, floating_point T>
auto constexpr saturate(T x) noexcept -> T {
    if constexpr (open) return clamp(x, epsilon<T>, T(1) - epsilon<T>);
    else return clamp(x, T(0), T(1));
}

template<typename T>
auto constexpr mod(T x, T y) noexcept -> T requires floating_point<T> || std::integral<T> {
    if constexpr (std::integral<T>) return x % y;
    else return fmod(x, y);
}

template<typename T>
auto constexpr pmod(T x, T y) noexcept -> T requires floating_point<T> || std::integral<T> {
    if constexpr (std::integral<T>) return (x % y + y) % y;
    else {
        auto r = fmod(x, y);
        if (r < T(0)) r += y;
        return r >= y ? T(0) : r;
    }
}

template<typename T>
auto constexpr guarded_div(T x, T y) noexcept -> T {
    return x / y;
}

template<floating_point T>
auto constexpr guarded_div(T x, T y) noexcept -> T {
    return abs(y) < epsilon<T> ? T(0.0) : x / y;
}

template<typename T>
auto constexpr sqr(T x) noexcept -> T requires requires(T x) { {x * x} noexcept -> std::convertible_to<T>; } {
    return x * x;
}

template<std::integral T>
auto constexpr pow(T x, T n) noexcept -> T {
    auto y = T(1);
    while (n) {
        if (n & 1)
            y = y * x;
        x = x * x;
        n >>= 1;
    }
    return y;
}

template<floating_point T>
auto constexpr pow(T x, usize n) noexcept -> T {
    auto y = T(1);
    for (auto i = 0; i < n; ++i)
        y *= x;
    return y;
}

template<usize n, usize d = 1, bool guarded = false, typename T>
auto constexpr pow(T x) noexcept -> T requires(d == 1 || floating_point<T>) {
    if constexpr (guarded && d % 2 == 0) x = max(T(0), x);
    auto y = [&] {
        if constexpr (d == 1) return x;
        else if constexpr (d == 2) return sqrt(x);
        else if constexpr (d == 3) return cbrt(x);
        else return pow(x, T(1) / T(d));
    }();
    if constexpr (n == 0) return T(1);
    else if constexpr (n == 1) return y;
    else if constexpr (n % 2 == 0) return sqr(pow<n / 2>(y));
    else return sqr(pow<n / 2>(y)) * y;
}

template<bool nonzero = false, typename T>
auto constexpr sign(T x) noexcept -> i32 requires floating_point<T> || std::integral<T> {
    if constexpr (nonzero) return x < T(0) ? -1 : 1;
    else return (x > T(0)) - (x < T(0));
}

}

#include <metatron/core/native/arithmetic.hpp>
