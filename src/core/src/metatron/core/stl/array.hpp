#pragma once
#include <metatron/core/infra/arithmetic.hpp>
#include <metatron/core/stl/concept.hpp>
#include <tuple>

namespace mttr::core {

template<typename... Ts>
struct array final {
    auto constexpr static size = sizeof...(Ts);

    template<usize idx>
    using type = std::tuple_element_t<idx, std::tuple<Ts...>>;

    template<typename T>
    auto constexpr static contains = (std::same_as<T, Ts> || ...);

    template<typename T>
    auto constexpr static index = [] -> usize {
        auto idx = 0;
        auto _ = ((std::same_as<T, Ts> ? false : (++idx, true)) && ...);
        return idx;
    }();
};

}
