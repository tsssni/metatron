#pragma once
#include <metatron/render/accel/interaction.hpp>
#include <metatron/core/infra/command.hpp>

namespace mttr::render {

struct Acceleration final {
    core::tlas tlas;
    core::span<buf<core::blas>> blas;
    Divider const* dividers = nullptr;
    buf<u32> instances;

    Acceleration(core::span<twinv<Divider>> dividers, core::recorder& recorder) noexcept;

    [[mttr::device]] auto operator()(core::Ray const& r, Accel_Flags flags, fv2 const& range) const noexcept -> Accel_Interaction;
};

}
