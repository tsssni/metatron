#pragma once
#include <metatron/core/infra/type.hpp>
#include <metatron/core/stl/concept.hpp>
#include <bit>

namespace mttr::core {

template<std::unsigned_integral T>
auto constexpr bit_reverse(T x) noexcept -> T;

template<std::unsigned_integral T>
auto constexpr align(T size, T alignment) noexcept -> T {
    if (!std::has_single_bit(alignment)) return 0;
    return (size + alignment - 1) & ~(alignment - 1);
}

}

#include <metatron/core/native/bit.hpp>
