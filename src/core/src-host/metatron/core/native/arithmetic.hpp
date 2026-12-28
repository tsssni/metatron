#pragma once
#include <algorithm>
#include <bit>

namespace mttr::core {

template<typename T>
auto constexpr min(T x, T y) noexcept -> T requires floating_point<T> || std::integral<T> {
    return std::min(x, y);
}

template<typename T>
auto constexpr max(T x, T y) noexcept -> T requires floating_point<T> || std::integral<T> {
    return std::max(x, y);
}

template<typename T>
auto constexpr clamp(T x, T l, T r) noexcept -> T requires floating_point<T> || std::integral<T> {
    return std::clamp(x, l, r);
}

template<floating_point T>
auto constexpr lerp(T x, T y, T alpha) noexcept -> T {
    return (T(1) - alpha) * x + alpha * y;
}

template<typename T>
auto constexpr log2i(T x) noexcept -> usize {
    return std::bit_width(usize(x)) - 1uz;
}

}
