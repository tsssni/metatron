#pragma once

namespace mttr::core {

template<std::unsigned_integral T>
auto constexpr bit_reverse(T x) noexcept -> T {
    if constexpr (std::same_as<T, u32>) return __builtin_bitreverse32(x);
    else if constexpr (std::same_as<T, u64>) return __builtin_bitreverse64(x);
}

}
