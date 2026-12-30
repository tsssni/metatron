#pragma once
#include <metatron/core/native/builtin.hpp>

namespace mttr::core {

namespace device {

template<floating_point T, usize N>
[[mttr::builtin, gnu::const]] auto dot(vec<T, N> x, vec<T, N> y) noexcept -> T;
template<typename T, usize N>
[[mttr::builtin, gnu::const]] auto length(vec<T, N> x) noexcept -> T;
template<typename T, usize N>
[[mttr::builtin, gnu::const]] auto normalize(vec<T, N> x) noexcept -> vec<T, N>;
template<typename T>
[[mttr::builtin, gnu::const]] auto cross(vec<T, 3> x, vec<T, 3> y) noexcept -> vec<T, 3>;
template<typename T>
[[mttr::builtin, gnu::const]] auto reflect(vec<T, 3> i, vec<T, 3> n) noexcept -> vec<T, 3>;
template<typename T>
[[mttr::builtin, gnu::const]] auto refract(vec<T, 3> i, vec<T, 3> n, T eta) noexcept -> vec<T, 3>;

}

template<typename T, usize size>
auto constexpr dot(vector<T, size> const& x, vector<T, size> const& y) noexcept -> T {
    if constexpr (floating_point<T> && size >= 2 && size <= 4) {
        if !consteval { return device::dot(device::pack(x), device::pack(y)); }
    }
    auto acc = x[0] * y[0];
    for (auto i = 1uz; i < size; ++i) acc += x[i] * y[i];
    return acc;
}

template<typename T>
auto constexpr cross(vector<T, 3> const& x, vector<T, 3> const& y) noexcept -> vector<T, 3> {
    return device::unpack(device::cross(device::pack(x), device::pack(y)));
}

template<floating_point T, usize size>
auto constexpr length(vector<T, size> const& x) noexcept -> T {
    return device::length(device::pack(x));
}

template<bool guarded, floating_point T, usize size>
auto constexpr normalize(vector<T, size> const& x) noexcept -> vector<T, size> {
    if constexpr (guarded) {
        auto l = length(x);
        return l <= minv<T> ? vector<T, size>{T(0.0)} : x / l;
    } else {
        return device::unpack(device::normalize(device::pack(x)));
    }
}

template<floating_point T>
auto constexpr reflect(vector<T, 3> const& in, vector<T, 3> const& n) noexcept -> vector<T, 3> {
    return device::unpack(device::reflect(device::pack(in), device::pack(n)));
}

template<floating_point T>
auto constexpr refract(vector<T, 3> const& in, vector<T, 3> const& n, T const& eta) noexcept -> vector<T, 3> {
    return device::unpack(device::refract(device::pack(in), device::pack(n), T(1) / eta));
}

template<typename T, usize size>
auto constexpr abs(vector<T, size> const& x) noexcept -> vector<T, size> requires floating_point<T> || std::integral<T> {
    if constexpr (std::unsigned_integral<T>) return x;
    else return device::unpack(__builtin_elementwise_abs(device::pack(x)));
}

template<floating_point T, usize size>
auto constexpr floor(vector<T, size> const& x) noexcept -> vector<T, size> {
    return device::unpack(__builtin_elementwise_floor(device::pack(x)));
}

template<floating_point T, usize size>
auto constexpr ceil(vector<T, size> const& x) noexcept -> vector<T, size> {
    return device::unpack(__builtin_elementwise_ceil(device::pack(x)));
}

template<floating_point T, usize size>
auto constexpr round(vector<T, size> const& x) noexcept -> vector<T, size> {
    return device::unpack(__builtin_elementwise_round(device::pack(x)));
}

template<floating_point T, usize size>
auto constexpr exp(vector<T, size> const& x) noexcept -> vector<T, size> {
    return device::unpack(__builtin_elementwise_exp(device::pack(x)));
}

template<std::totally_ordered T, usize size>
auto constexpr min(vector<T, size> const& x, vector<T, size> const& y) noexcept -> vector<T, size> {
    if constexpr (floating_point<T>) return device::unpack(__builtin_elementwise_minnum(device::pack(x), device::pack(y)));
    else return device::unpack(__builtin_elementwise_min(device::pack(x), device::pack(y)));
}

template<std::totally_ordered T, usize size>
auto constexpr max(vector<T, size> const& x, vector<T, size> const& y) noexcept -> vector<T, size> {
    if constexpr (floating_point<T>) return device::unpack(__builtin_elementwise_maxnum(device::pack(x), device::pack(y)));
    else return device::unpack(__builtin_elementwise_max(device::pack(x), device::pack(y)));
}

template<std::totally_ordered T, usize size>
auto constexpr clamp(vector<T, size> const& x, vector<T, size> const& l, vector<T, size> const& r) noexcept -> vector<T, size> {
    auto a = device::pack(x);
    auto lo = device::pack(l);
    auto hi = device::pack(r);
    if constexpr (floating_point<T>) return device::unpack(device::fclamp(a, lo, hi));
    else if constexpr (std::signed_integral<T>) return device::unpack(device::sclamp(a, lo, hi));
    else return device::unpack(device::uclamp(a, lo, hi));
}

template<floating_point T, usize size>
auto constexpr lerp(vector<T, size> const& x, vector<T, size> const& y, vector<T, size> const& alpha) noexcept -> vector<T, size> {
    return device::unpack(device::lerp(device::pack(x), device::pack(y), device::pack(alpha)));
}

template<floating_point T, usize size>
auto constexpr lerp(vector<T, size> const& x, vector<T, size> const& y, T const& alpha) noexcept -> vector<T, size> {
    return lerp(x, y, vector<T, size>{alpha});
}

template<typename T, usize size>
auto constexpr mod(vector<T, size> const& x, T const& m) noexcept -> vector<T, size> requires floating_point<T> || std::integral<T> {
    return mod(x, vector<T, size>{m});
}

template<typename T, usize size>
auto constexpr mod(vector<T, size> const& x, vector<T, size> const& m) noexcept -> vector<T, size> requires floating_point<T> || std::integral<T> {
    if constexpr (floating_point<T>) return device::unpack(__builtin_elementwise_fmod(device::pack(x), device::pack(m)));
    else return device::unpack(device::pack(x) % device::pack(m));
}

}
