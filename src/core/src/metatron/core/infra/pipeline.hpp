#pragma once
#include <metatron/core/infra/command.hpp>
#include <metatron/core/infra/protocol.hpp>
#include <metatron/core/infra/vector.hpp>
#include <metatron/core/stl/array.hpp>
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
    template<typename F>
    auto table() const noexcept -> auto const&;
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
template<typename F>
auto cartesian<Ts...>::table() const noexcept -> auto const& {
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

    auto static constexpr entries = []<usize... Is>(std::index_sequence<Is...>) {
        using Fn = std::remove_cvref_t<F>;
        auto entry = []<usize I>() {
            return []<usize... Js>(std::index_sequence<Js...>) {
                return Fn{}.template operator()<typename Ts::ts::template type<(I / strides[Js]) % sizes[Js]>...>();
            }(std::index_sequence_for<Ts...>{});
        };
        return std::array{entry.template operator()<Is>()...};
    }(std::make_index_sequence<total>{});
    return entries;
}

template<auto F, typename C, typename D>
concept dispatchable = array<
    auto (*)(C&, D) noexcept -> void,
    auto (*)(C&, D, D) noexcept -> void
>::template contains<decltype(F)>;

struct pipenc final {
    struct contents;
    std::unique_ptr<contents> impl;

    pipenc(recorder& r) noexcept;
    ~pipenc() noexcept;

    template<auto F, typename... Ts, typename C>
    auto dispatch(C const& ctx, u32 count, std::source_location loc = std::source_location::current()) noexcept -> void requires dispatchable<F, C, u32>;

    template<auto F, typename... Ts, typename C>
    auto dispatch(C const& ctx, uv2 count, std::source_location loc = std::source_location::current()) noexcept -> void requires dispatchable<F, C, uv2>;

    template<auto F, typename... Ts, typename C>
    auto dispatch(C const& ctx, uv3 count, std::source_location loc = std::source_location::current()) noexcept -> void requires dispatchable<F, C, uv3>;
};

}

#include <metatron/core/backend/pipeline.hpp>
