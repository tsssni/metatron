#pragma once
#include <metatron/core/native/builtin.hpp>

namespace mttr::core {

namespace device::matrix {

template<usize W1, usize H1, usize W2, typename T>
[[mttr::builtin]] auto mul(vec<T, W1 * H1> a, vec<T, W2 * W1> b) noexcept -> vec<T, W2 * H1>;
template<usize W, usize H, typename T>
[[mttr::builtin]] auto mul_mv(vec<T, W * H> a, vec<T, W> b) noexcept -> vec<T, H>;
template<usize W, usize H, typename T>
[[mttr::builtin]] auto mul_vm(vec<T, H> a, vec<T, W * H> b) noexcept -> vec<T, W>;
template<usize W, usize H, typename T>
[[mttr::builtin]] auto transpose(vec<T, W * H> m) noexcept -> vec<T, H * W>;
template<usize N, typename T>
[[mttr::builtin]] auto determinant(vec<T, N * N> m) noexcept -> T;
template<usize N, typename T>
[[mttr::builtin]] auto inverse(vec<T, N * N> m) noexcept -> vec<T, N * N>;

}

template<typename T, usize dim0, usize... rest>
template<usize... rhs_dims>
auto constexpr matrix<T, dim0, rest...>::operator|(matrix<T, rhs_dims...> const& rhs) const noexcept -> typename product<rhs_dims...>::type requires(product<rhs_dims...>::valid) {
    using P = product<rhs_dims...>;
    using product_t = typename P::type;

    if constexpr (P::h_n > 0) {
        auto result = product_t{};
        for (auto i = 0uz; i < dim0; ++i)
            result[i] = storage[i] | rhs[i];
        return result;
    } else if constexpr (P::r_n == 1) {
        return device::unpack(device::matrix::mul_mv<P::lds[0], P::lds[1]>(device::pack(*this), device::pack(rhs)));
    } else if constexpr (P::l_n == 1) {
        return device::unpack(device::matrix::mul_vm<P::rds[0], P::rds[1]>(device::pack(*this), device::pack(rhs)));
    } else {
        return device::unpack<P::rds[0], P::lds[1]>(device::matrix::mul<P::lds[0], P::lds[1], P::rds[0]>(device::pack(*this), device::pack(rhs)));
    }
}

template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator+(matrix const& rhs) const noexcept -> matrix {
    if constexpr (sizeof...(rest) == 0) {
        return device::unpack(device::pack(*this) + device::pack(rhs));
    } else {
        auto m = matrix{};
        for (auto i = 0uz; i < dim0; ++i) m[i] = storage[i] + rhs[i];
        return m;
    }
}
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator+(T const& rhs) const noexcept -> matrix {
    if constexpr (sizeof...(rest) == 0) {
        return device::unpack(device::pack(*this) + rhs);
    } else {
        auto m = matrix{};
        for (auto i = 0uz; i < dim0; ++i) m[i] = storage[i] + rhs;
        return m;
    }
}

template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator-(matrix const& rhs) const noexcept -> matrix {
    if constexpr (sizeof...(rest) == 0) {
        return device::unpack(device::pack(*this) - device::pack(rhs));
    } else {
        auto m = matrix{};
        for (auto i = 0uz; i < dim0; ++i) m[i] = storage[i] - rhs[i];
        return m;
    }
}
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator-(T const& rhs) const noexcept -> matrix {
    if constexpr (sizeof...(rest) == 0) {
        return device::unpack(device::pack(*this) - rhs);
    } else {
        auto m = matrix{};
        for (auto i = 0uz; i < dim0; ++i) m[i] = storage[i] - rhs;
        return m;
    }
}
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator-() const noexcept -> matrix {
    if constexpr (sizeof...(rest) == 0) {
        return device::unpack(-device::pack(*this));
    } else {
        auto m = matrix{};
        for (auto i = 0uz; i < dim0; ++i) m[i] = -storage[i];
        return m;
    }
}

template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator*(matrix const& rhs) const noexcept -> matrix {
    if constexpr (sizeof...(rest) == 0) {
        return device::unpack(device::pack(*this) * device::pack(rhs));
    } else {
        auto m = matrix{};
        for (auto i = 0uz; i < dim0; ++i) m[i] = storage[i] * rhs[i];
        return m;
    }
}
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator*(T const& rhs) const noexcept -> matrix {
    if constexpr (sizeof...(rest) == 0) {
        return device::unpack(device::pack(*this) * rhs);
    } else {
        auto m = matrix{};
        for (auto i = 0uz; i < dim0; ++i) m[i] = storage[i] * rhs;
        return m;
    }
}

template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator/(matrix const& rhs) const noexcept -> matrix {
    if constexpr (sizeof...(rest) == 0) {
        return device::unpack(device::pack(*this) / device::pack(rhs));
    } else {
        auto m = matrix{};
        for (auto i = 0uz; i < dim0; ++i) m[i] = storage[i] / rhs[i];
        return m;
    }
}
template<typename T, usize dim0, usize... rest>
auto constexpr matrix<T, dim0, rest...>::operator/(T const& rhs) const noexcept -> matrix {
    if constexpr (sizeof...(rest) == 0) {
        return device::unpack(device::pack(*this) / rhs);
    } else {
        auto m = matrix{};
        for (auto i = 0uz; i < dim0; ++i) m[i] = storage[i] / rhs;
        return m;
    }
}

template<typename T, usize w, usize h>
auto constexpr transpose(matrix<T, w, h> const& m) noexcept -> matrix<T, h, w> {
    return device::unpack<h, w>(device::matrix::transpose<w, h>(device::pack(m)));
}

template<floating_point T, usize n>
auto constexpr determinant(matrix<T, n, n> const& m) noexcept -> T {
    return device::matrix::determinant<n>(device::pack(m));
}

template<floating_point T, usize n>
auto constexpr inverse(matrix<T, n, n> const& m) noexcept -> matrix<T, n, n> {
    return device::unpack<n, n>(device::matrix::inverse<n>(device::pack(m)));
}

}
