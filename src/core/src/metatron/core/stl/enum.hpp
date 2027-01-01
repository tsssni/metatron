#pragma once
#include <type_traits>
#include <utility>

namespace mttr {

template<typename E>
auto constexpr operator|(E a, E b) noexcept -> E requires std::is_scoped_enum_v<E> {
    return E(std::to_underlying(a) | std::to_underlying(b));
}

template<typename E>
auto constexpr operator&(E a, E b) noexcept -> E requires std::is_scoped_enum_v<E> {
    return E(std::to_underlying(a) & std::to_underlying(b));
}

template<typename E>
auto constexpr operator!(E a) noexcept -> bool requires std::is_scoped_enum_v<E> {
    return std::to_underlying(a) == 0;
}

template<typename E>
auto constexpr operator~(E a) noexcept -> E requires std::is_scoped_enum_v<E> {
    return E(~std::to_underlying(a));
}

template<typename E>
auto constexpr operator|=(E& a, E b) noexcept -> E& requires std::is_scoped_enum_v<E> {
    return a = a | b;
}

template<typename E>
auto constexpr operator&=(E& a, E b) noexcept -> E& requires std::is_scoped_enum_v<E> {
    return a = a & b;
}

}
