#pragma once
#include <utility>

namespace mttr::core {

template<typename T, usize dim0, usize... rest>
template<usize... rhs_dims>
auto constexpr matrix<T, dim0, rest...>::operator|(matrix<T, rhs_dims...> const& rhs) const noexcept -> typename product<rhs_dims...>::type requires(product<rhs_dims...>::valid) {
    using P = product<rhs_dims...>;
    using product_t = typename P::type;
    auto constexpr pds = product_t::dimensions;
    auto result = product_t{};

    if constexpr (P::h_n > 0) {
        for (auto i = 0uz; i < dim0; ++i)
            result[i] = storage[i] | rhs[i];
    } else if constexpr (P::r_n == 1) {
        for (auto c = 0uz; c < P::lds[0]; ++c)
            result += storage[c] * rhs[c];
    } else if constexpr (P::l_n == 1) {
        for (auto c = 0uz; c < pds[0]; ++c) {
            auto z = (*this) * rhs[c];
            auto sum = T(0);
            for (auto r = 0uz; r < P::lds[0]; ++r)
                sum += z[r];
            result[c] = sum;
        }
    } else {
        for (auto c = 0uz; c < pds[0]; ++c)
            result[c] = (*this) | rhs[c];
    }

    return result;
}

template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator+(matrix const& rhs) const noexcept -> matrix {
    auto m = matrix{};
    for (auto i = 0uz; i < dim0; ++i) m[i] = storage[i] + rhs[i];
    return m;
}
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator+(T const& rhs) const noexcept -> matrix {
    auto m = matrix{};
    for (auto i = 0uz; i < dim0; ++i) m[i] = storage[i] + rhs;
    return m;
}

template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator-(matrix const& rhs) const noexcept -> matrix {
    auto m = matrix{};
    for (auto i = 0uz; i < dim0; ++i) m[i] = storage[i] - rhs[i];
    return m;
}
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator-(T const& rhs) const noexcept -> matrix {
    auto m = matrix{};
    for (auto i = 0uz; i < dim0; ++i) m[i] = storage[i] - rhs;
    return m;
}
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator-() const noexcept -> matrix {
    auto m = matrix{};
    for (auto i = 0uz; i < dim0; ++i) m[i] = -storage[i];
    return m;
}

template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator*(matrix const& rhs) const noexcept -> matrix {
    auto m = matrix{};
    for (auto i = 0uz; i < dim0; ++i) m[i] = storage[i] * rhs[i];
    return m;
}
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator*(T const& rhs) const noexcept -> matrix {
    auto m = matrix{};
    for (auto i = 0uz; i < dim0; ++i) m[i] = storage[i] * rhs;
    return m;
}

template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator/(matrix const& rhs) const noexcept -> matrix {
    auto m = matrix{};
    for (auto i = 0uz; i < dim0; ++i) m[i] = storage[i] / rhs[i];
    return m;
}
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator/(T const& rhs) const noexcept -> matrix {
    auto m = matrix{};
    for (auto i = 0uz; i < dim0; ++i) m[i] = storage[i] / rhs;
    return m;
}

template<typename T, usize w, usize h>
auto constexpr transpose(matrix<T, w, h> const& m) noexcept -> matrix<T, h, w> {
    auto result = matrix<T, h, w>{};
    for (auto i = 0uz; i < h; ++i)
        for (auto j = 0uz; j < w; ++j)
            result[i][j] = m[j][i];
    return result;
}

}
