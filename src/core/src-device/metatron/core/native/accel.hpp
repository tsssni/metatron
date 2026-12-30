#pragma once
#include <metatron/core/native/builtin.hpp>

namespace mttr::core {

namespace device::accel {

[[mttr::builtin]] auto trace(
    u32 idx,
    vec<f32, 3> o, vec<f32, 3> d, f32 tmin, f32 tmax,
    u32 mask, bool any_hit
) noexcept -> bool;
[[mttr::builtin]] auto instance() noexcept -> u32;
[[mttr::builtin]] auto primitive() noexcept -> u32;
[[mttr::builtin]] auto bary() noexcept -> vec<f32, 2>;
[[mttr::builtin]] auto t() noexcept -> f32;
[[mttr::builtin]] auto front() noexcept -> bool;

[[mttr::builtin, clang::convergent]] auto reorder(u32 hint, u32 bits) noexcept -> void;

}

auto inline tlas::operator()(Ray const& r, fv2 const& range, u8 mask, bool any_hit) const noexcept -> hit {
    if (!device::accel::trace(idx, device::pack(r.o), device::pack(r.d), range[0], range[1], u32(mask), any_hit))
        return {};
    return {
        .instance = device::accel::instance(),
        .primitive = device::accel::primitive(),
        .bary = device::unpack(device::accel::bary()),
        .t = device::accel::t(),
        .front = device::accel::front(),
    };
}

namespace ser {

auto inline reorder(u32 hint, u32 bits) noexcept -> void {
    device::accel::reorder(hint, bits);
}

}

}
