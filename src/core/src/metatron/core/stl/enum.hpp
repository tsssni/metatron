#pragma once
#include <type_traits>
#include <utility>

namespace mttr {

template<typename E>
requires std::is_scoped_enum_v<E>
auto constexpr operator|(E a, E b) noexcept -> E {
    return E(std::to_underlying(a) | std::to_underlying(b));
}

template<typename E>
requires std::is_scoped_enum_v<E>
auto constexpr operator&(E a, E b) noexcept -> E {
    return E(std::to_underlying(a) & std::to_underlying(b));
}

template<typename E>
requires std::is_scoped_enum_v<E>
auto constexpr operator!(E a) noexcept -> bool {
    return std::to_underlying(a) == 0;
}

template<typename E>
requires std::is_scoped_enum_v<E>
auto constexpr operator~(E a) noexcept -> E {
    return E(~std::to_underlying(a));
}

template<typename E>
requires std::is_scoped_enum_v<E>
auto constexpr operator|=(E& a, E b) noexcept -> E& {
    return a = a | b;
}

template<typename E>
requires std::is_scoped_enum_v<E>
auto constexpr operator&=(E& a, E b) noexcept -> E& {
    return a = a & b;
}

}
