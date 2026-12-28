#pragma once
#include <metatron/core/infra/type.hpp>
#include <metatron/core/stl/concept.hpp>

namespace mttr::core {

template<typename T, usize... dims>
struct matrix;

namespace device {

template<typename T, usize N>
using vec = T __attribute__((ext_vector_type(N)));

template<typename T>
concept packable = requires { typename T::element; T::dimensions; }
    && T::dimensions.size() == 1
    && (floating_point<typename T::element> || std::integral<typename T::element>);

template<typename T, usize N>
auto constexpr pack(matrix<T, N> const& v) noexcept -> vec<T, N> {
    auto out = vec<T, N>{};
    for (auto i = 0uz; i < N; ++i) out[i] = v[i];
    return out;
}

template<typename T, usize C, usize R>
auto constexpr pack(matrix<T, C, R> const& m) noexcept -> vec<T, C * R> {
    auto out = vec<T, C * R>{};
    for (auto c = 0uz; c < C; ++c)
        for (auto r = 0uz; r < R; ++r)
            out[c * R + r] = m[c][r];
    return out;
}

template<typename T, usize N>
auto constexpr unpack(vec<T, N> v) noexcept -> matrix<T, N> {
    auto out = matrix<T, N>{};
    for (auto i = 0uz; i < N; ++i) out[i] = v[i];
    return out;
}

template<usize C, usize R, typename T>
auto constexpr unpack(vec<T, C * R> v) noexcept -> matrix<T, C, R> {
    auto out = matrix<T, C, R>{};
    for (auto c = 0uz; c < C; ++c)
        for (auto r = 0uz; r < R; ++r)
            out[c][r] = v[c * R + r];
    return out;
}

}

}
