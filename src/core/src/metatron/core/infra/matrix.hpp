#pragma once
#include <metatron/core/infra/arithmetic.hpp>
#include <metatron/core/stl/concept.hpp>
#include <array>
#include <span>
#include <tuple>
#include <utility>

namespace glz {

template<typename>
struct meta;

}

namespace mttr::core {

// forward declaration to support the declaration of 0d matrix
template<typename T, usize... dims>
struct matrix;

template<typename T, usize dim0, usize... rest>
auto consteval matalign() noexcept -> usize {
    using E = std::conditional_t<sizeof...(rest) == 0, T, matrix<T, rest...>>;
    auto bytes = sizeof(E) * dim0;
    auto natural = bytes & (~bytes + 1uz);
    return max(alignof(E), min(natural, 16uz));
}

template<typename T, usize dim0, usize... rest>
struct alignas(matalign<T, dim0, rest...>()) matrix<T, dim0, rest...> final {
    using element = std::conditional_t<sizeof...(rest) == 0, T, matrix<T, rest...>>;
    auto constexpr static dimensions = std::array<usize, 1 + sizeof...(rest)>{dim0, rest...};

    template<usize... rhs_dims>
    struct product final {
        auto static constexpr l_n = dimensions.size();
        auto static constexpr r_n = sizeof...(rhs_dims);
        auto static constexpr a_n = min(l_n, r_n);
        auto static constexpr b_n = max(l_n, r_n);
        auto static constexpr h_n = b_n > 2 ? b_n - 2 : 0uz;
        auto static constexpr lds = dimensions;
        auto static constexpr rds = std::array<usize, r_n>{rhs_dims...};
        auto static constexpr valid = true
            && b_n > 1
            && b_n - a_n < 2
            && std::equal(lds.begin(), lds.begin() + h_n, rds.begin())
            && lds[h_n] == rds[h_n + (r_n == b_n)];

        template<usize dim>
        auto static constexpr extent() noexcept -> usize {
            if constexpr (dim < h_n) return lds[dim];
            else if constexpr (dim == h_n && r_n == b_n) return rds[h_n];
            else return lds[h_n + 1];
        }

        template<usize... dims>
        auto static eval(std::index_sequence<dims...>) -> matrix<T, extent<dims>()...>;

        using type = decltype(eval(std::make_index_sequence<a_n>{}));
    };

    constexpr matrix() noexcept;

    // directly use Element instead of template type to enable auto inference
    constexpr matrix(std::initializer_list<element const> initializer_list) noexcept;

    // make convertible elements accepatable by 1d matrix intialization
    template<typename E>
    constexpr matrix(std::initializer_list<E const> initializer_list) noexcept requires(dimensions.size() == 1uz && std::convertible_to<E, element>);

    template<typename E>
    constexpr matrix(std::span<E const> initializer_list) noexcept requires std::convertible_to<E, element>;

    template<std::convertible_to<T> U>
    explicit constexpr matrix(U&& scalar) noexcept;

    template<std::convertible_to<T>... Args>
    explicit constexpr matrix(Args&&... args) noexcept requires(dimensions.size() > 1 && sizeof...(Args) <= min(* (dimensions.end() - 2), * (dimensions.end() - 1)));

    template<std::convertible_to<T> U, typename... Args, usize rhs_dim0>
    constexpr matrix(matrix<U, rhs_dim0, rest...> const& rhs, Args&&... args) noexcept requires(std::convertible_to<Args, element> && ...);
    template<std::convertible_to<T> U, typename... Args, usize rhs_dim0>
    constexpr matrix(matrix<U, rhs_dim0, rest...>&& rhs, Args&&... args) noexcept requires(std::convertible_to<Args, element> && ...);

    template<usize rhs_dim0, usize rhs_dim1>
    constexpr matrix(matrix<T, rhs_dim0, rest...> const& rhs0, matrix<T, rhs_dim1, rest...> const& rhs1) noexcept;
    template<usize rhs_dim0, usize rhs_dim1>
    constexpr matrix(matrix<T, rhs_dim0, rest...>&& rhs0, matrix<T, rhs_dim1, rest...>&& rhs1) noexcept;

    template<std::convertible_to<T> U, usize rhs_dim0, usize... rhs_rest>
    auto constexpr operator=(matrix<U, rhs_dim0, rhs_rest...> const& rhs) noexcept -> matrix& requires(sizeof...(rest) == sizeof...(rhs_rest));
    template<std::convertible_to<T> U, usize rhs_dim0, usize... rhs_rest>
    auto constexpr operator=(matrix<U, rhs_dim0, rhs_rest...>&& rhs) noexcept -> matrix& requires(sizeof...(rest) == sizeof...(rhs_rest));
    auto constexpr operator[](usize idx) noexcept -> element&;
    auto constexpr operator[](usize idx) const noexcept -> element const&;

    template<usize... rhs_dims>
    auto constexpr operator|(matrix<T, rhs_dims...> const& rhs) const noexcept -> typename product<rhs_dims...>::type requires(product<rhs_dims...>::valid);

    auto constexpr operator+(matrix const& rhs) const noexcept -> matrix;
    auto constexpr operator+=(matrix const& rhs) noexcept -> matrix&;
    auto constexpr operator+(T const& rhs) const noexcept -> matrix;
    auto constexpr operator+=(T const& rhs) noexcept -> matrix&;
    auto constexpr operator+() noexcept -> matrix;

    auto constexpr operator-(matrix const& rhs) const noexcept -> matrix;
    auto constexpr operator-=(matrix const& rhs) noexcept -> matrix&;
    auto constexpr operator-(T const& rhs) const noexcept -> matrix;
    auto constexpr operator-=(T const& rhs) noexcept -> matrix&;
    auto constexpr operator-() const noexcept -> matrix;

    auto constexpr operator*(matrix const& rhs) const noexcept -> matrix;
    auto constexpr operator*=(matrix const& rhs) noexcept -> matrix&;
    auto constexpr operator*(T const& rhs) const noexcept -> matrix;
    auto constexpr operator*=(T const& rhs) noexcept -> matrix&;

    auto constexpr operator/(matrix const& rhs) const noexcept -> matrix;
    auto constexpr operator/=(matrix const& rhs) noexcept -> matrix&;
    auto constexpr operator/(T const& rhs) const noexcept -> matrix;
    auto constexpr operator/=(T const& rhs) noexcept -> matrix&;

    auto constexpr operator==(matrix const& rhs) const noexcept -> bool;
    auto constexpr operator<(matrix const& rhs) const noexcept -> bool;
    auto constexpr operator<=(matrix const& rhs) const noexcept -> bool;
    auto constexpr operator>(matrix const& rhs) const noexcept -> bool;
    auto constexpr operator>=(matrix const& rhs) const noexcept -> bool;

    operator std::span<element, dim0>() noexcept;
    operator std::span<element const, dim0>() const noexcept;

    auto constexpr data() noexcept -> T*;
    auto constexpr data() const noexcept -> T const*;
    auto constexpr size() const noexcept -> usize;
    template<usize idx>
    auto constexpr get() const noexcept -> element const& requires(idx < dim0);
    template<usize idx>
    auto constexpr get() noexcept -> element& requires(idx < dim0);

private:
    std::array<element, dim0> storage{};

    template<typename U, usize... dims>
    friend struct matrix;
    friend struct glz::meta<matrix>;
};

template<typename T, usize dim0, usize... rest>
constexpr matrix<T, dim0, rest...>::matrix() noexcept {
    if constexpr (floating_point<element> || std::integral<element>)
        for (auto& line : storage) line = element{0};
    else
        for (auto& line : storage) line = element{};
}

template<typename T, usize dim0, usize... rest>
constexpr matrix<T, dim0, rest...>::matrix(std::initializer_list<element const> initializer_list) noexcept {
    if (initializer_list.size() > 1) {
        auto n = min(dim0, initializer_list.size());
        auto it = initializer_list.begin();
        for (auto i = 0uz; i < n; ++i) storage[i] = it[i];
    } else if (initializer_list.size() == 1) {
        for (auto& line : storage) line = *initializer_list.begin();
    }
}

template<typename T, usize dim0, usize... rest>
template<typename E>
constexpr matrix<T, dim0, rest...>::matrix(std::initializer_list<E const> initializer_list) noexcept requires(dimensions.size() == 1uz && std::convertible_to<E, element>) {
    if (initializer_list.size() > 1) {
        auto n = min(dim0, initializer_list.size());
        auto it = initializer_list.begin();
        for (auto i = 0uz; i < n; ++i) storage[i] = it[i];
    } else if (initializer_list.size() == 1) {
        for (auto& line : storage) line = *initializer_list.begin();
    }
}

template<typename T, usize dim0, usize... rest>
template<typename E>
constexpr matrix<T, dim0, rest...>::matrix(std::span<E const> initializer_list) noexcept requires std::convertible_to<E, element> {
    if (initializer_list.size() > 1) {
        auto n = min(dim0, initializer_list.size());
        for (auto i = 0uz; i < n; ++i) storage[i] = initializer_list[i];
    } else if (initializer_list.size() == 1) {
        for (auto& line : storage) line = initializer_list[0];
    }
}

template<typename T, usize dim0, usize... rest>
template<std::convertible_to<T> U>
constexpr matrix<T, dim0, rest...>::matrix(U&& scalar) noexcept {
    if constexpr (dimensions.size() == 1) {
        for (auto& line : storage) line = scalar;
    } else if constexpr (dimensions.size() == 2) {
        auto constexpr diagonal_n = min(dimensions[0], dimensions[1]);
        for (auto i = 0uz; i < diagonal_n; ++i)
            storage[i][i] = std::forward<U>(scalar);
    } else {
        for (auto& line : storage) line = element{std::forward<U>(scalar)};
    }
}

template<typename T, usize dim0, usize... rest>
template<std::convertible_to<T>... Args>
constexpr matrix<T, dim0, rest...>::matrix(Args&&... args) noexcept requires(dimensions.size() > 1 && sizeof...(Args) <= min(* (dimensions.end() - 2), * (dimensions.end() - 1))) {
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
    if constexpr (dim0 > rhs_dim0) {
        auto constexpr n = min(dim0 - rhs_dim0, rhs_dim1);
        for (auto i = 0uz; i < n; ++i) storage[rhs_dim0 + i] = rhs1.storage[i];
    }
}

template<typename T, usize dim0, usize... rest>
template<usize rhs_dim0, usize rhs_dim1>
constexpr matrix<T, dim0, rest...>::matrix(matrix<T, rhs_dim0, rest...>&& rhs0, matrix<T, rhs_dim1, rest...>&& rhs1) noexcept {
    *this = std::move(rhs0);
    if constexpr (dim0 > rhs_dim0) {
        auto constexpr n = min(dim0 - rhs_dim0, rhs_dim1);
        for (auto i = 0uz; i < n; ++i) storage[rhs_dim0 + i] = std::move(rhs1.storage[i]);
    }
}

template<typename T, usize dim0, usize... rest>
template<std::convertible_to<T> U, usize rhs_dim0, usize... rhs_rest>
auto constexpr matrix<T, dim0, rest...>::operator=(matrix<U, rhs_dim0, rhs_rest...> const& rhs) noexcept -> matrix& requires(sizeof...(rest) == sizeof...(rhs_rest)) {
    auto constexpr n = min(dim0, rhs_dim0);
    for (auto i = 0uz; i < n; ++i) storage[i] = rhs.storage[i];
    return *this;
}

template<typename T, usize dim0, usize... rest>
template<std::convertible_to<T> U, usize rhs_dim0, usize... rhs_rest>
auto constexpr matrix<T, dim0, rest...>::operator=(matrix<U, rhs_dim0, rhs_rest...>&& rhs) noexcept -> matrix& requires(sizeof...(rest) == sizeof...(rhs_rest)) {
    auto constexpr n = min(dim0, rhs_dim0);
    for (auto i = 0uz; i < n; ++i) storage[i] = std::move(rhs.storage[i]);
    return *this;
}

template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator[](usize idx) noexcept -> element& { return storage[idx]; }
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator[](usize idx) const noexcept -> element const& { return storage[idx]; }

template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator+=(matrix const& rhs) noexcept -> matrix& { return *this = *this + rhs; }
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator+=(T const& rhs) noexcept -> matrix& { return *this = *this + rhs; }
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator+() noexcept -> matrix { return *this; }

template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator-=(matrix const& rhs) noexcept -> matrix& { return *this = *this - rhs; }
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator-=(T const& rhs) noexcept -> matrix& { return *this = *this - rhs; }

template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator*=(matrix const& rhs) noexcept -> matrix& { return *this = *this * rhs; }
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator*=(T const& rhs) noexcept -> matrix& { return *this = *this * rhs; }

template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator/=(matrix const& rhs) noexcept -> matrix& { return *this = *this / rhs; }
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator/=(T const& rhs) noexcept -> matrix& { return *this = *this / rhs; }

template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator==(matrix const& rhs) const noexcept -> bool {
    for (auto i = 0uz; i < dim0; ++i)
        if (!(storage[i] == rhs[i])) return false;
    return true;
}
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
auto constexpr matrix<T, dim0, rest...>::data() noexcept -> T* {
    if constexpr (dimensions.size() == 1) return storage.data();
    else return storage[0].data();
}
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::data() const noexcept -> T const* {
    if constexpr (dimensions.size() == 1) return storage.data();
    else return storage[0].data();
}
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
auto constexpr transpose(matrix<T, w, h> const& m) noexcept -> matrix<T, h, w>;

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
    } else if constexpr (n == 4) {
        auto s0 = m[0][0] * m[1][1] - m[0][1] * m[1][0];
        auto s1 = m[0][0] * m[1][2] - m[0][2] * m[1][0];
        auto s2 = m[0][0] * m[1][3] - m[0][3] * m[1][0];
        auto s3 = m[0][1] * m[1][2] - m[0][2] * m[1][1];
        auto s4 = m[0][1] * m[1][3] - m[0][3] * m[1][1];
        auto s5 = m[0][2] * m[1][3] - m[0][3] * m[1][2];

        auto c5 = m[2][2] * m[3][3] - m[2][3] * m[3][2];
        auto c4 = m[2][1] * m[3][3] - m[2][3] * m[3][1];
        auto c3 = m[2][1] * m[3][2] - m[2][2] * m[3][1];
        auto c2 = m[2][0] * m[3][3] - m[2][3] * m[3][0];
        auto c1 = m[2][0] * m[3][2] - m[2][2] * m[3][0];
        auto c0 = m[2][0] * m[3][1] - m[2][1] * m[3][0];

        return s0 * c5 - s1 * c4 + s2 * c3 + s3 * c2 - s4 * c1 + s5 * c0;
    } else {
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

template<typename T, usize... dims>
auto constexpr operator+(T const& lhs, matrix<T, dims...> const& rhs) noexcept -> matrix<T, dims...> { return rhs + lhs; }
template<typename T, usize... dims>
auto constexpr operator-(T const& lhs, matrix<T, dims...> const& rhs) noexcept -> matrix<T, dims...> { return -rhs + lhs; }
template<typename T, usize... dims>
auto constexpr operator*(T const& lhs, matrix<T, dims...> const& rhs) noexcept -> matrix<T, dims...> { return rhs * lhs; }
template<typename T, usize... dims>
auto constexpr operator/(T const& lhs, matrix<T, dims...> const& rhs) noexcept -> matrix<T, dims...> { return matrix<T, dims...>{lhs} / rhs; }

template<usize idx, typename T, usize dim0, usize... rest>
auto constexpr get(matrix<T, dim0, rest...> const& m) noexcept -> typename matrix<T, dim0, rest...>::element const& requires(idx < dim0) { return m.template get<idx>(); }
template<usize idx, typename T, usize dim0, usize... rest>
auto constexpr get(matrix<T, dim0, rest...>& m) noexcept -> typename matrix<T, dim0, rest...>::element& requires(idx < dim0) { return m.template get<idx>(); }

template<floating_point T, usize w, usize h>
auto constexpr least_squares(matrix<T, w, h> const& a, matrix<T, h> const& b) noexcept -> matrix<T, w> {
    auto a_t = transpose(a);
    return inverse(a_t | a) | (a_t | b);
}

template<floating_point T, usize n>
auto constexpr cramer(matrix<T, n, n> const& a, matrix<T, n> const& b) noexcept -> matrix<T, n> {
    T det_a = determinant(a);
    auto result = matrix<T, n>{};
    for (auto i = 0uz; i < n; ++i) {
        auto a_i = a;
        a_i[i] = b;
        result[i] = determinant(a_i) / det_a;
    }

    return result;
}

template<floating_point T, usize n, usize m>
auto constexpr cramer(matrix<T, n, n> const& a, matrix<T, m, n> const& b) noexcept -> matrix<T, m, n> {
    T det_a = determinant(a);
    auto result = matrix<T, m, n>{};
    if constexpr (n == 2) {
        for (auto j = 0uz; j < m; ++j) {
            result[j][0] = (a[1][1] * b[j][0] - a[1][0] * b[j][1]) / det_a;
            result[j][1] = (a[0][0] * b[j][1] - a[0][1] * b[j][0]) / det_a;
        }
    } else {
        for (auto j = 0uz; j < m; ++j) {
            for (auto i = 0uz; i < n; ++i) {
                auto a_i = a;
                a_i[i] = b[j];
                result[j][i] = determinant(a_i) / det_a;
            }
        }
    }

    return result;
}

}

namespace std {

template<typename T, mttr::usize dim0, mttr::usize... rest>
struct tuple_size<mttr::core::matrix<T, dim0, rest...>> : std::integral_constant<size_t, dim0> {};

template<mttr::usize I, typename T, mttr::usize dim0, mttr::usize... rest>
struct tuple_element<I, mttr::core::matrix<T, dim0, rest...>> {
    using type = typename mttr::core::matrix<T, dim0, rest...>::element;
};

}

namespace mttr {

#define MTTR_MATRIX_ALIAS(p, T) \
    template<usize... dims> \
    using p##m = core::matrix<T, dims...>; \
    using p##m11 = p##m<1, 1>; \
    using p##m12 = p##m<1, 2>; \
    using p##m13 = p##m<1, 3>; \
    using p##m14 = p##m<1, 4>; \
    using p##m21 = p##m<2, 1>; \
    using p##m22 = p##m<2, 2>; \
    using p##m23 = p##m<2, 3>; \
    using p##m24 = p##m<2, 4>; \
    using p##m31 = p##m<3, 1>; \
    using p##m32 = p##m<3, 2>; \
    using p##m33 = p##m<3, 3>; \
    using p##m34 = p##m<3, 4>; \
    using p##m41 = p##m<4, 1>; \
    using p##m42 = p##m<4, 2>; \
    using p##m43 = p##m<4, 3>; \
    using p##m44 = p##m<4, 4>; \
    using p##m1 = p##m11; \
    using p##m2 = p##m22; \
    using p##m3 = p##m33; \
    using p##m4 = p##m44;

MTTR_MATRIX_ALIAS(h, f16)
MTTR_MATRIX_ALIAS(f, f32)
MTTR_MATRIX_ALIAS(d, f64)
MTTR_MATRIX_ALIAS(i, i32)
MTTR_MATRIX_ALIAS(u, u32)
MTTR_MATRIX_ALIAS(ill, i64)
MTTR_MATRIX_ALIAS(ull, u64)
MTTR_MATRIX_ALIAS(b, byte)
MTTR_MATRIX_ALIAS(uz, usize)

#undef MTTR_MATRIX_ALIAS

}

#include <metatron/core/native/matrix.hpp>
