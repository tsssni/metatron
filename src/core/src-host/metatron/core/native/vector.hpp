#pragma once

namespace mttr::core {

template<typename T, usize size>
auto constexpr dot(vector<T, size> const& x, vector<T, size> const& y) noexcept -> T {
    auto result = T{};
    for (auto i = 0; i < size; ++i)
        result += x[i] * y[i];
    return result;
}

template<typename T>
auto constexpr cross(vector<T, 3> const& x, vector<T, 3> const& y) noexcept -> vector<T, 3> {
    return {
        x[1] * y[2] - x[2] * y[1],
        x[2] * y[0] - x[0] * y[2],
        x[0] * y[1] - x[1] * y[0]
    };
}

template<floating_point T, usize size>
auto constexpr length(vector<T, size> const& x) noexcept -> T { return sqrt(dot(x, x)); }

template<bool guarded, floating_point T, usize size>
auto constexpr normalize(vector<T, size> const& x) noexcept -> vector<T, size> {
    if constexpr (guarded) {
        auto l = length(x);
        return l <= minv<T> ? vector<T, size>{T(0.0)} : x / l;
    } else return x / length(x);
}

template<floating_point T>
auto constexpr reflect(vector<T, 3> const& in, vector<T, 3> const& n) noexcept -> vector<T, 3> {
    return T(2.0) * n * dot(-in, n) + in;
}

template<floating_point T>
auto constexpr refract(vector<T, 3> const& in, vector<T, 3> const& n, T const& eta) noexcept -> vector<T, 3> {
    auto cos_theta_i = dot(-in, n);
    auto cos_2_theta_t = T(1.0) - (T(1.0) - sqr(cos_theta_i)) / sqr(eta);
    if (cos_2_theta_t < T(0.0)) return vector<T, 3>{T(0.0)};
    return in / eta + (cos_theta_i / eta - sqrt(cos_2_theta_t)) * n;
}

template<typename T, usize size>
auto constexpr abs(vector<T, size> const& x) noexcept -> vector<T, size> requires floating_point<T> || std::integral<T> {
    return foreach([](T const& v, usize) noexcept -> T { return abs(v); }, x);
}

template<floating_point T, usize size>
auto constexpr floor(vector<T, size> const& x) noexcept -> vector<T, size> {
    return foreach([](T const& v, usize) noexcept -> T { return floor(v); }, x);
}

template<floating_point T, usize size>
auto constexpr ceil(vector<T, size> const& x) noexcept -> vector<T, size> {
    return foreach([](T const& v, usize) noexcept -> T { return ceil(v); }, x);
}

template<floating_point T, usize size>
auto constexpr round(vector<T, size> const& x) noexcept -> vector<T, size> {
    return foreach([](T const& v, usize) noexcept -> T { return round(v); }, x);
}

template<floating_point T, usize size>
auto constexpr exp(vector<T, size> const& x) noexcept -> vector<T, size> {
    return foreach([](T const& v, usize) noexcept -> T { return exp(v); }, x);
}

template<std::totally_ordered T, usize size>
auto constexpr min(vector<T, size> const& x, vector<T, size> const& y) noexcept -> vector<T, size> {
    return foreach([](T const& a, T const& b, usize) noexcept -> T { return min(a, b); }, x, y);
}

template<std::totally_ordered T, usize size>
auto constexpr max(vector<T, size> const& x, vector<T, size> const& y) noexcept -> vector<T, size> {
    return foreach([](T const& a, T const& b, usize) noexcept -> T { return max(a, b); }, x, y);
}

template<std::totally_ordered T, usize size>
auto constexpr clamp(vector<T, size> const& x, vector<T, size> const& l, vector<T, size> const& r) noexcept -> vector<T, size> {
    return foreach([&l, &r](T const& v, usize i) noexcept -> T { return clamp(v, l[i], r[i]); }, x);
}

template<floating_point T, usize size>
auto constexpr lerp(vector<T, size> const& x, vector<T, size> const& y, T const& alpha) noexcept -> vector<T, size> {
    return (T{1.0} - alpha) * x + alpha * y;
}

template<floating_point T, usize size>
auto constexpr lerp(vector<T, size> const& x, vector<T, size> const& y, vector<T, size> const& alpha) noexcept -> vector<T, size> {
    return (T{1.0} - alpha) * x + alpha * y;
}

template<typename T, usize size>
auto constexpr mod(vector<T, size> const& x, T const& m) noexcept -> vector<T, size> requires floating_point<T> || std::integral<T> {
    return foreach([&m](T const& v, usize) noexcept -> T { return mod(v, m); }, x);
}

template<typename T, usize size>
auto constexpr mod(vector<T, size> const& x, vector<T, size> const& m) noexcept -> vector<T, size> requires floating_point<T> || std::integral<T> {
    return foreach([&m](T const& v, usize i) noexcept -> T { return mod(v, m[i]); }, x);
}

}
