#pragma once
#include <metatron/core/infra/type.hpp>
#include <metatron/core/stl/concept.hpp>

namespace mttr::core {

template<typename T>
auto constexpr abs(T x) noexcept -> T requires floating_point<T> || std::integral<T>;
template<floating_point T>
auto constexpr signbit(T x) noexcept -> bool;
template<floating_point T>
auto constexpr fmod(T x, T y) noexcept -> T;
template<floating_point T>
auto constexpr sqrt(T x) noexcept -> T;
template<floating_point T>
auto constexpr cbrt(T x) noexcept -> T;
template<floating_point T>
auto constexpr pow(T x, T y) noexcept -> T;
template<floating_point T>
auto constexpr exp(T x) noexcept -> T;
template<floating_point T>
auto constexpr log(T x) noexcept -> T;
template<floating_point T>
auto constexpr log2(T x) noexcept -> T;
template<floating_point T>
auto constexpr sin(T x) noexcept -> T;
template<floating_point T>
auto constexpr cos(T x) noexcept -> T;
template<floating_point T>
auto constexpr cosh(T x) noexcept -> T;
template<floating_point T>
auto constexpr asin(T x) noexcept -> T;
template<floating_point T>
auto constexpr acos(T x) noexcept -> T;
template<floating_point T>
auto constexpr atan2(T y, T x) noexcept -> T;
template<floating_point T>
auto constexpr atanh(T x) noexcept -> T;
template<floating_point T>
auto constexpr floor(T x) noexcept -> T;
template<floating_point T>
auto constexpr ceil(T x) noexcept -> T;
template<floating_point T>
auto constexpr round(T x) noexcept -> T;
template<floating_point T>
auto constexpr erf(T x) noexcept -> T;
template<floating_point T>
auto constexpr fma(T x, T y, T z) noexcept -> T;

}

#include <metatron/core/native/cmath.hpp>
