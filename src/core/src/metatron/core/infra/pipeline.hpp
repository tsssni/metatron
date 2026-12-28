#pragma once
#include <metatron/core/infra/command.hpp>
#include <metatron/core/infra/protocol.hpp>
#include <metatron/core/infra/vector.hpp>
#include <array>
#include <memory>
#include <source_location>
#include <tuple>
#include <type_traits>
#include <utility>

namespace mttr::core {

template<polymorphic... Ts>
struct cartesian final {
    std::tuple<Ts...> tags;
    auto static constexpr total = (Ts::ts::size * ... * 1uz);

    constexpr cartesian() noexcept = default;
    constexpr cartesian(cartesian<> const&) noexcept;
    constexpr cartesian(Ts... tags) noexcept : tags(tags...) {}

    auto index() const noexcept -> usize;
    template<typename F, typename... Args>
    auto operator()(F&& f, Args&&... args) const noexcept -> void;
};

template<>
struct cartesian<> final {};

cartesian() -> cartesian<>;
template<polymorphic... Ts>
cartesian(Ts...) -> cartesian<Ts...>;

template<polymorphic... Ts>
constexpr cartesian<Ts...>::cartesian(cartesian<> const&) noexcept {}

template<polymorphic... Ts>
auto cartesian<Ts...>::index() const noexcept -> usize {
    auto static constexpr sizes = std::array<usize, sizeof...(Ts)>{Ts::ts::size...};
    auto idx = 0uz;
    [&]<usize... Is>(std::index_sequence<Is...>) {
        ((idx = idx * sizes[Is] + std::get<Is>(tags).type()), ...);
    }(std::index_sequence_for<Ts...>{});
    return idx;
}

template<polymorphic... Ts>
template<typename F, typename... Args>
auto cartesian<Ts...>::operator()(F&& f, Args&&... args) const noexcept -> void {
    auto static constexpr sizes = std::array<usize, sizeof...(Ts)>{Ts::ts::size...};
    auto static constexpr strides = [] {
        auto s = std::array<usize, sizeof...(Ts)>{};
        auto acc = 1uz;
        for (auto i = sizeof...(Ts); i-- > 0;) {
            s[i] = acc;
            acc *= sizes[i];
        }
        return s;
    }();

    auto static constexpr table = []<usize... Is>(std::index_sequence<Is...>) {
        using Fn = std::remove_cvref_t<F>;
        auto entry = []<usize I>() {
            return []<usize... Js>(std::index_sequence<Js...>) {
                return Fn{}.template operator()<typename Ts::ts::template type<(I / strides[Js]) % sizes[Js]>...>();
            }(std::index_sequence_for<Ts...>{});
        };
        return std::array{entry.template operator()<Is>()...};
    }(std::make_index_sequence<total>{});

    table[index()](std::forward<Args>(args)...);
}

struct invocation final {
    uv3 global;
    uv3 local;
    uv3 group;
    uv3 groups;
};

struct pipenc final {
    struct contents;
    std::unique_ptr<contents> impl;

    pipenc(recorder& r) noexcept;
    ~pipenc() noexcept;

    template<auto F, typename C>
    auto dispatch(C const& ctx, uv3 groups, uv3 invocs, std::source_location loc = std::source_location::current()) noexcept -> void requires std::invocable<decltype(F), C&, invocation>;
    template<auto F, typename C>
    auto dispatch(C const& ctx, uv3 size, std::source_location loc = std::source_location::current()) noexcept -> void requires std::invocable<decltype(F), C&, invocation>;
};

}

#include <metatron/core/backend/pipeline.hpp>
