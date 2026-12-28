#pragma once
#include <metatron/core/native/builtin.hpp>

namespace mttr::core {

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
        return device::unpack<1>(device::pack(*this) * device::pack<1, P::lds[0]>(rhs));
    } else if constexpr (P::l_n == 1) {
        return device::unpack<1>(device::pack<P::rds[1], 1>(*this) * device::pack(rhs));
    } else {
        return device::unpack(device::pack(*this) * device::pack(rhs));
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
    return device::unpack(__builtin_matrix_transpose(device::pack(m)));
}

}
