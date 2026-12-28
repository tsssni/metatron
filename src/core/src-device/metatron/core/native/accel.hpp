#pragma once
#include <metatron/core/native/builtin.hpp>

namespace mttr::core {

namespace device::accel {

[[mttr::builtin]] auto trace(
    u32 idx,
    vec<f32, 3> o, vec<f32, 3> d, vec<f32, 2> range,
    u8 mask, bool any_hit,
    u32* instance, u32* primitive,
    vec<f32, 2>* bary, f32* t, bool* front
) noexcept -> void;

[[mttr::builtin, clang::convergent]] auto reorder(u32 hint, u32 bits) noexcept -> void;

}

auto inline tlas::operator()(Ray const& r, fv2 const& range, u8 mask, bool any_hit) const noexcept -> hit {
    auto h = hit{};
    auto bary = device::vec<f32, 2>{};
    device::accel::trace(
        idx,
        device::pack(r.o),
        device::pack(r.d),
        device::pack(range),
        mask, any_hit,
        &h.instance, &h.primitive,
        &bary, &h.t, &h.front
    );
    h.bary = device::unpack(bary);
    return h;
}

namespace ser {

auto inline reorder(u32 hint, u32 bits) noexcept -> void {
    device::accel::reorder(hint, bits);
}

}

}
