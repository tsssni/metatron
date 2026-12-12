#pragma once
#include <metatron/render/accel/interaction.hpp>
#include <metatron/core/infra/command.hpp>
#include <span>
#include <vector>

namespace mtt::render {

struct Acceleration final {
    core::tlas tlas;
    std::vector<core::blas> blas;
    buf<Divider const*> dividers;
    buf<u32> instances;

    Acceleration(std::span<Divider const* const> dividers, core::recorder& recorder) noexcept;

    auto operator()(
        core::Ray const& r,
        Accel_Flags flags, fv2 const& range
    ) const noexcept -> Accel_Interaction;
};

}
