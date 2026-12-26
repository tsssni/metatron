#pragma once
#include <algorithm>
#include <utility>

namespace mtt::core {

template<typename T, usize dim0, usize... rest>
constexpr matrix<T, dim0, rest...>::matrix() noexcept {
    if constexpr (floating_point<element> || std::integral<element>)
        storage.fill(element{0});
    else
        storage.fill(element{});
}

template<typename T, usize dim0, usize... rest>
constexpr matrix<T, dim0, rest...>::matrix(std::initializer_list<element const> initializer_list) noexcept {
    if (initializer_list.size() > 1)
        std::copy_n(initializer_list.begin(), min(dim0, initializer_list.size()), storage.begin());
    else if (initializer_list.size() == 1)
        for (auto& line : storage) line = *initializer_list.begin();
}

template<typename T, usize dim0, usize... rest>
template<typename E>
constexpr matrix<T, dim0, rest...>::matrix(std::initializer_list<E const> initializer_list) noexcept requires(dimensions.size() == 1uz && std::convertible_to<E, element>) {
    if (initializer_list.size() > 1)
        std::copy_n(initializer_list.begin(), min(dim0, initializer_list.size()), storage.begin());
    else if (initializer_list.size() == 1)
        for (auto& line : storage) line = *initializer_list.begin();
}

template<typename T, usize dim0, usize... rest>
template<typename E>
constexpr matrix<T, dim0, rest...>::matrix(std::span<E const> initializer_list) noexcept requires std::convertible_to<E, element> {
    if (initializer_list.size() > 1)
        std::copy_n(initializer_list.begin(), min(dim0, initializer_list.size()), storage.begin());
    else if (initializer_list.size() == 1)
        for (auto& line : storage) line = *initializer_list.begin();
}

template<typename T, usize dim0, usize... rest>
template<std::convertible_to<T> U>
constexpr matrix<T, dim0, rest...>::matrix(U&& scalar) noexcept {
    if constexpr (dimensions.size() == 1) {
        storage.fill(scalar);
    } else if constexpr (dimensions.size() == 2) {
        auto constexpr diagonal_n = min(dimensions[0], dimensions[1]);
        for (auto i = 0; i < diagonal_n; ++i)
            storage[i][i] = std::forward<U>(scalar);
    } else
        for (auto& line : storage) line = element{std::forward<U>(scalar)};
}

template<typename T, usize dim0, usize... rest>
template<std::convertible_to<T>... Args>
constexpr matrix<T, dim0, rest...>::matrix(Args&&... args) noexcept requires(dimensions.size() > 1 && sizeof...(Args) <= min(*(dimensions.end() - 2), *(dimensions.end() - 1))) {
    if constexpr (dimensions.size() > 2)
        for (auto& line : storage) line = {args...};
    else
        [this, args...]<usize... i>(std::index_sequence<i...>) {
            ((storage[i][i] = args), ...);
        }(std::make_index_sequence<sizeof...(Args)>{});
}

template<typename T, usize dim0, usize... rest>
template<std::convertible_to<T> U, typename... Args, usize rhs_dim0>
constexpr matrix<T, dim0, rest...>::matrix(matrix<U, rhs_dim0, rest...> const& rhs, Args&&... args) noexcept requires(std::convertible_to<Args, element> && ...) {
    *this = rhs;
    if constexpr (dim0 > rhs_dim0)
        [this, &args...]<usize... i>(std::index_sequence<i...>) {
            ((storage[rhs_dim0 + i] = std::forward<Args>(args)), ...);
        }(std::make_index_sequence<min(sizeof...(args), dim0 - rhs_dim0)>{});
}

template<typename T, usize dim0, usize... rest>
template<std::convertible_to<T> U, typename... Args, usize rhs_dim0>
constexpr matrix<T, dim0, rest...>::matrix(matrix<U, rhs_dim0, rest...>&& rhs, Args&&... args) noexcept requires(std::convertible_to<Args, element> && ...) {
    *this = std::move(rhs);
    if constexpr (dim0 > rhs_dim0)
        [this, &args...]<usize... i>(std::index_sequence<i...>) {
            ((storage[rhs_dim0 + i] = std::forward<Args>(args)), ...);
        }(std::make_index_sequence<min(sizeof...(args), dim0 - rhs_dim0)>{});
}

template<typename T, usize dim0, usize... rest>
template<usize rhs_dim0, usize rhs_dim1>
constexpr matrix<T, dim0, rest...>::matrix(matrix<T, rhs_dim0, rest...> const& rhs0, matrix<T, rhs_dim1, rest...> const& rhs1) noexcept {
    *this = rhs0;
    if constexpr (dim0 > rhs_dim0)
        std::copy_n(rhs1.storage.begin(), min(dim0 - rhs_dim0, rhs_dim1), storage.begin() + rhs_dim0);
}

template<typename T, usize dim0, usize... rest>
template<usize rhs_dim0, usize rhs_dim1>
constexpr matrix<T, dim0, rest...>::matrix(matrix<T, rhs_dim0, rest...>&& rhs0, matrix<T, rhs_dim1, rest...>&& rhs1) noexcept {
    *this = std::move(rhs0);
    if constexpr (dim0 > rhs_dim0)
        std::move(rhs1.storage.begin(), rhs1.storage.begin() + min(dim0 - rhs_dim0, rhs_dim1), storage.begin() + rhs_dim0);
}

template<typename T, usize dim0, usize... rest>
template<std::convertible_to<T> U, usize rhs_dim0, usize... rhs_rest>
auto constexpr matrix<T, dim0, rest...>::operator=(matrix<U, rhs_dim0, rhs_rest...> const& rhs) noexcept -> matrix& requires(sizeof...(rest) == sizeof...(rhs_rest)) {
    std::copy_n(rhs.storage.begin(), min(dim0, rhs_dim0), storage.begin());
    return *this;
}

template<typename T, usize dim0, usize... rest>
template<std::convertible_to<T> U, usize rhs_dim0, usize... rhs_rest>
auto constexpr matrix<T, dim0, rest...>::operator=(matrix<U, rhs_dim0, rhs_rest...>&& rhs) noexcept -> matrix& requires(sizeof...(rest) == sizeof...(rhs_rest)) {
    std::move(rhs.storage.begin(), rhs.storage.begin() + min(dim0, rhs_dim0), storage.begin());
    return *this;
}

template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator[](usize idx) noexcept -> element& { return storage[idx]; }
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator[](usize idx) const noexcept -> element const& { return storage[idx]; }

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
    for (auto i = 0; i < dim0; ++i) m[i] = storage[i] + rhs[i];
    return m;
}
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator+=(matrix const& rhs) noexcept -> matrix& { return *this = *this + rhs; }
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator+(T const& rhs) const noexcept -> matrix {
    auto m = matrix{};
    for (auto i = 0; i < dim0; ++i) m[i] = storage[i] + rhs;
    return m;
}
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator+=(T const& rhs) noexcept -> matrix& { return *this = *this + rhs; }
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator+() noexcept -> matrix { return *this; }

template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator-(matrix const& rhs) const noexcept -> matrix {
    auto m = matrix{};
    for (auto i = 0; i < dim0; ++i) m[i] = storage[i] - rhs[i];
    return m;
}
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator-=(matrix const& rhs) noexcept -> matrix& { return *this = *this - rhs; }
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator-(T const& rhs) const noexcept -> matrix {
    auto m = matrix{};
    for (auto i = 0; i < dim0; ++i) m[i] = storage[i] - rhs;
    return m;
}
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator-=(T const& rhs) noexcept -> matrix& { return *this = *this - rhs; }
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator-() const noexcept -> matrix {
    auto m = matrix{};
    for (auto i = 0; i < dim0; ++i) m[i] = -storage[i];
    return m;
}

template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator*(matrix const& rhs) const noexcept -> matrix {
    auto m = matrix{};
    for (auto i = 0; i < dim0; ++i) m[i] = storage[i] * rhs[i];
    return m;
}
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator*=(matrix const& rhs) noexcept -> matrix& { return *this = *this * rhs; }
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator*(T const& rhs) const noexcept -> matrix {
    auto m = matrix{};
    for (auto i = 0; i < dim0; ++i) m[i] = storage[i] * rhs;
    return m;
}
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator*=(T const& rhs) noexcept -> matrix& { return *this = *this * rhs; }

template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator/(matrix const& rhs) const noexcept -> matrix {
    auto m = matrix{};
    for (auto i = 0; i < dim0; ++i) m[i] = storage[i] / rhs[i];
    return m;
}
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator/=(matrix const& rhs) noexcept -> matrix& { return *this = *this / rhs; }
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator/(T const& rhs) const noexcept -> matrix {
    auto m = matrix{};
    for (auto i = 0; i < dim0; ++i) m[i] = storage[i] / rhs;
    return m;
}
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator/=(T const& rhs) noexcept -> matrix& { return *this = *this / rhs; }

template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator<(matrix const& rhs) const noexcept -> bool {
    for (auto i = 0uz; i < dim0; ++i)
        if (!(storage[i] < rhs[i])) return false;
    return true;
}
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator<=(matrix const& rhs) const noexcept -> bool {
    for (auto i = 0uz; i < dim0; ++i)
        if (!(storage[i] <= rhs[i])) return false;
    return true;
}
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator>(matrix const& rhs) const noexcept -> bool {
    for (auto i = 0uz; i < dim0; ++i)
        if (!(storage[i] > rhs[i])) return false;
    return true;
}
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator>=(matrix const& rhs) const noexcept -> bool {
    for (auto i = 0uz; i < dim0; ++i)
        if (!(storage[i] >= rhs[i])) return false;
    return true;
}

template<typename T, usize dim0, usize... rest>
matrix<T, dim0, rest...>::operator std::span<element, dim0>() noexcept { return storage; }
template<typename T, usize dim0, usize... rest>
matrix<T, dim0, rest...>::operator std::span<element const, dim0>() const noexcept { return storage; }

template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::data() noexcept -> T* { return (T*)&storage; }
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::data() const noexcept -> T const* { return (T const*)&storage; }
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::size() const noexcept -> usize {
    auto s = 1uz;
    for (auto d : dimensions) s *= d;
    return s;
}

template<typename T, usize dim0, usize... rest>
template<usize idx>
auto constexpr matrix<T, dim0, rest...>::get() const noexcept -> element const& requires(idx < dim0) { return storage[idx]; }
template<typename T, usize dim0, usize... rest>
template<usize idx>
auto constexpr matrix<T, dim0, rest...>::get() noexcept -> element& requires(idx < dim0) { return storage[idx]; }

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
