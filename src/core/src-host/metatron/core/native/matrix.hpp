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

template<floating_point T, usize n>
auto constexpr determinant(matrix<T, n, n> const& m) noexcept -> T {
    if constexpr (n == 1) {
        return m[0][0];
    } else if constexpr (n == 2) {
        return m[0][0] * m[1][1] - m[0][1] * m[1][0];
    } else if constexpr (n == 3) {
        return T(0)
            + m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1])
            - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0])
            + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
    } else {
        // upper triangular matrix
        auto u = m;
        auto det = T(1);

        for (auto i = 0uz; i < n; ++i) {
            auto pivot_row = i;
            auto max_val = abs(u[i][i]);

            for (auto j = i + 1; j < n; ++j)
                if (auto curr_val = abs(u[j][i]); curr_val > max_val) {
                    max_val = curr_val;
                    pivot_row = j;
                }

            if (max_val < epsilon<T>) return T(0);
            if (pivot_row != i) {
                std::swap(u[i], u[pivot_row]);
                det = -det;
            }
            det *= u[i][i];

            for (auto j = i + 1; j < n; ++j) {
                auto factor = u[j][i] / u[i][i];
                for (auto k = i + 1; k < n; ++k)
                    u[j][k] -= factor * u[i][k];
            }
        }

        return det;
    }
}

template<floating_point T, usize n>
auto constexpr inverse(matrix<T, n, n> const& m) noexcept -> matrix<T, n, n> {
    if constexpr (n == 1) {
        return matrix<T, n, n>(T(1) / m[0][0]);
    } else if constexpr (n == 2) {
        auto det = m[0][0] * m[1][1] - m[0][1] * m[1][0];
        auto inv_det = guarded_div(T(1), det);

        auto result = matrix<T, 2, 2>{};
        result[0][0] = m[1][1] * inv_det;
        result[0][1] = -m[0][1] * inv_det;
        result[1][0] = -m[1][0] * inv_det;
        result[1][1] = m[0][0] * inv_det;
        return result;
    } else if constexpr (n == 3) {
        auto c00 = m[1][1] * m[2][2] - m[1][2] * m[2][1];
        auto c01 = -(m[1][0] * m[2][2] - m[1][2] * m[2][0]);
        auto c02 = m[1][0] * m[2][1] - m[1][1] * m[2][0];

        auto c10 = -(m[0][1] * m[2][2] - m[0][2] * m[2][1]);
        auto c11 = m[0][0] * m[2][2] - m[0][2] * m[2][0];
        auto c12 = -(m[0][0] * m[2][1] - m[0][1] * m[2][0]);

        auto c20 = m[0][1] * m[1][2] - m[0][2] * m[1][1];
        auto c21 = -(m[0][0] * m[1][2] - m[0][2] * m[1][0]);
        auto c22 = m[0][0] * m[1][1] - m[0][1] * m[1][0];

        auto det = m[0][0] * c00 + m[0][1] * c01 + m[0][2] * c02;
        auto inv_det = guarded_div(T(1), det);

        auto result = matrix<T, 3, 3>{};
        result[0][0] = c00 * inv_det;
        result[0][1] = c10 * inv_det;
        result[0][2] = c20 * inv_det;
        result[1][0] = c01 * inv_det;
        result[1][1] = c11 * inv_det;
        result[1][2] = c21 * inv_det;
        result[2][0] = c02 * inv_det;
        result[2][1] = c12 * inv_det;
        result[2][2] = c22 * inv_det;
        return result;
    } else if constexpr (n == 4) {
        auto s0 = m[0][0] * m[1][1] - m[1][0] * m[0][1];
        auto s1 = m[0][0] * m[1][2] - m[1][0] * m[0][2];
        auto s2 = m[0][0] * m[1][3] - m[1][0] * m[0][3];
        auto s3 = m[0][1] * m[1][2] - m[1][1] * m[0][2];
        auto s4 = m[0][1] * m[1][3] - m[1][1] * m[0][3];
        auto s5 = m[0][2] * m[1][3] - m[1][2] * m[0][3];

        auto c5 = m[2][2] * m[3][3] - m[3][2] * m[2][3];
        auto c4 = m[2][1] * m[3][3] - m[3][1] * m[2][3];
        auto c3 = m[2][1] * m[3][2] - m[3][1] * m[2][2];
        auto c2 = m[2][0] * m[3][3] - m[3][0] * m[2][3];
        auto c1 = m[2][0] * m[3][2] - m[3][0] * m[2][2];
        auto c0 = m[2][0] * m[3][1] - m[3][0] * m[2][1];

        auto det = s0 * c5 - s1 * c4 + s2 * c3 + s3 * c2 - s4 * c1 + s5 * c0;
        auto inv_det = guarded_div(T(1), det);

        auto result = matrix<T, 4, 4>{};
        result[0][0] = (m[1][1] * c5 - m[1][2] * c4 + m[1][3] * c3) * inv_det;
        result[0][1] = (-m[0][1] * c5 + m[0][2] * c4 - m[0][3] * c3) * inv_det;
        result[0][2] = (m[3][1] * s5 - m[3][2] * s4 + m[3][3] * s3) * inv_det;
        result[0][3] = (-m[2][1] * s5 + m[2][2] * s4 - m[2][3] * s3) * inv_det;

        result[1][0] = (-m[1][0] * c5 + m[1][2] * c2 - m[1][3] * c1) * inv_det;
        result[1][1] = (m[0][0] * c5 - m[0][2] * c2 + m[0][3] * c1) * inv_det;
        result[1][2] = (-m[3][0] * s5 + m[3][2] * s2 - m[3][3] * s1) * inv_det;
        result[1][3] = (m[2][0] * s5 - m[2][2] * s2 + m[2][3] * s1) * inv_det;

        result[2][0] = (m[1][0] * c4 - m[1][1] * c2 + m[1][3] * c0) * inv_det;
        result[2][1] = (-m[0][0] * c4 + m[0][1] * c2 - m[0][3] * c0) * inv_det;
        result[2][2] = (m[3][0] * s4 - m[3][1] * s2 + m[3][3] * s0) * inv_det;
        result[2][3] = (-m[2][0] * s4 + m[2][1] * s2 - m[2][3] * s0) * inv_det;

        result[3][0] = (-m[1][0] * c3 + m[1][1] * c1 - m[1][2] * c0) * inv_det;
        result[3][1] = (m[0][0] * c3 - m[0][1] * c1 + m[0][2] * c0) * inv_det;
        result[3][2] = (-m[3][0] * s3 + m[3][1] * s1 - m[3][2] * s0) * inv_det;
        result[3][3] = (m[2][0] * s3 - m[2][1] * s1 + m[2][2] * s0) * inv_det;

        return result;
    } else {
        auto augmented = matrix<T, n, n * 2>{};
        for (auto i = 0uz; i < n; ++i)
            for (auto j = 0uz; j < n; ++j)
                augmented[i][j] = m[i][j];
        for (auto i = 0uz; i < n; ++i)
            augmented[i][n + i] = T(1);

        // Gaussian-Jordan
        for (auto i = 0uz; i < n; ++i) {
            auto pivot_row = i;
            auto max_val = abs(augmented[i][i]);

            for (auto j = i + 1; j < n; ++j)
                if (auto curr_val = abs(augmented[j][i]); curr_val > max_val) {
                    max_val = curr_val;
                    pivot_row = j;
                }

            if (pivot_row != i) std::swap(augmented[i], augmented[pivot_row]);
            auto pivot = augmented[i][i];
            augmented[i] /= pivot;

            for (auto j = 0uz; j < n; ++j)
                if (j != i) {
                    auto factor = augmented[j][i];
                    augmented[j] -= factor * augmented[i];
                }
        }

        auto result = matrix<T, n, n>{};
        for (auto i = 0uz; i < n; ++i)
            for (auto j = 0uz; j < n; ++j)
                result[i][j] = augmented[i][n + j];
        return result;
    }
}

}
