#pragma once
#include <metatron/core/stl/array.hpp>
#include <utility>

namespace mttr::core {

template<typename... Ts>
union variant;

template<>
union variant<> {
    byte empty{};
};

template<typename T, typename... Ts>
union variant<T, Ts...> {
    using ts = array<T, Ts...>;

    constexpr variant() noexcept;
    template<std::same_as<T> U>
    constexpr variant(U const& v) noexcept;
    template<typename U>
    constexpr variant(U const& v) noexcept requires(!std::same_as<U, T> && ts::template contains<U>);

    template<typename U, typename S>
    auto constexpr get(this S&& self) noexcept -> auto&& requires ts::template contains<U>;

private:
    byte empty;
    T head;
    variant<Ts...> tail;
};

template<typename T, typename... Ts>
constexpr variant<T, Ts...>::variant() noexcept : empty{} {}

template<typename T, typename... Ts>
template<std::same_as<T> U>
constexpr variant<T, Ts...>::variant(U const& v) noexcept : head(v) {}

template<typename T, typename... Ts>
template<typename U>
constexpr variant<T, Ts...>::variant(U const& v) noexcept requires(!std::same_as<U, T> && ts::template contains<U>)
: tail(v) {}

template<typename T, typename... Ts>
template<typename U, typename S>
auto constexpr variant<T, Ts...>::get(this S&& self) noexcept -> auto&& requires ts::template contains<U> {
    if constexpr (std::same_as<U, T>) return (std::forward<S>(self).head);
    else return std::forward<S>(self).tail.template get<U>();
}

}
