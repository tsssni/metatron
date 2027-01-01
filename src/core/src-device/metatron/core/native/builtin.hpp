#pragma once
#include <metatron/core/infra/type.hpp>
#include <metatron/core/stl/concept.hpp>
#include <bit>

namespace mttr::core {

template<typename T, usize... dims>
struct matrix;

namespace device {

template<typename T, usize N>
using vec = T __attribute__((ext_vector_type(N)));

template<typename T, usize R, usize C>
using mat = T __attribute__((matrix_type(R, C)));

template<typename T>
concept packable = requires { typename T::element; T::dimensions; }
    && T::dimensions.size() == 1
    && (floating_point<typename T::element> || std::integral<typename T::element>);

template<typename T, usize N>
auto constexpr pack(matrix<T, N> const& v) noexcept -> vec<T, N> {
    if constexpr ((N == 2 || N == 4) && sizeof(v) == sizeof(vec<T, N>)) {
        if !consteval { return std::bit_cast<vec<T, N>>(v); }
    }
    auto out = vec<T, N>{};
    for (auto i = 0uz; i < N; ++i) out[i] = v[i];
    return out;
}

template<usize C, usize R, typename T, usize N>
auto constexpr pack(matrix<T, N> const& v) noexcept -> mat<T, R, C> requires(C * R == N && (C == 1 || R == 1)) {
    auto u = pack(v);
    auto out = mat<T, R, C>{};
    for (auto c = 0uz; c < C; ++c)
        for (auto r = 0uz; r < R; ++r)
            out[r][c] = u[c + r];
    return out;
}

template<typename T, usize C, usize R>
auto constexpr pack(matrix<T, C, R> const& m) noexcept -> mat<T, R, C> {
    auto out = mat<T, R, C>{};
    for (auto c = 0uz; c < C; ++c) {
        auto col = pack(m[c]);
        for (auto r = 0uz; r < R; ++r)
            out[r][c] = col[r];
    }
    return out;
}

template<typename T, usize N>
auto constexpr unpack(vec<T, N> v) noexcept -> matrix<T, N> {
    if constexpr ((N == 2 || N == 4) && sizeof(matrix<T, N>) == sizeof(vec<T, N>)) {
        if !consteval { return std::bit_cast<matrix<T, N>>(v); }
    }
    auto out = matrix<T, N>{};
    for (auto i = 0uz; i < N; ++i) out[i] = v[i];
    return out;
}

template<usize dim = 2, typename T, usize R, usize C>
auto constexpr unpack(mat<T, R, C> m) noexcept requires(dim == 2 || (dim == 1 && (R == 1 || C == 1))) {
    if constexpr (dim == 1) {
        auto v = vec<T, R * C>{};
        for (auto c = 0uz; c < C; ++c)
            for (auto r = 0uz; r < R; ++r)
                v[c + r] = m[r][c];
        return unpack(v);
    } else {
        auto out = matrix<T, C, R>{};
        for (auto c = 0uz; c < C; ++c) {
            auto col = vec<T, R>{};
            for (auto r = 0uz; r < R; ++r) col[r] = m[r][c];
            out[c] = unpack(col);
        }
        return out;
    }
}

}

}
