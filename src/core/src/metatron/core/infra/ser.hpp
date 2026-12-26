#pragma once
#include <metatron/core/infra/pipeline.hpp>
#include <metatron/core/infra/type.hpp>
#include <bit>

namespace mtt::core::ser {

auto reorder(u32 hint, u32 bits) noexcept -> void;

template<polymorphic... Ts>
auto reorder(cartesian<Ts...> const& c) noexcept -> void {
    reorder(u32(c.index()), u32(std::bit_width(cartesian<Ts...>::total - 1uz)));
}

template<polymorphic... Ts>
auto reorder(bool valid, cartesian<Ts...> const& c) noexcept -> void {
    reorder(valid ? u32(c.index()) + 1u : 0u, u32(std::bit_width(cartesian<Ts...>::total)));
}

}

#include <metatron/core/native/ser.hpp>
