#pragma once
#include <metatron/render/accel/interaction.hpp>
#include <metatron/render/emitter/interaction.hpp>
#include <span>

namespace mtt::render {

struct Emitter final {
    usize num_lights = 0;
    usize num_inf_lights = 0;
    buf<Area_Light> areas;
    buf<Radiator> lights;
    buf<u32> inf_lights;

    Emitter(
        std::span<Radiator const> radiators,
        std::span<Divider> dividers
    ) noexcept;

    auto sample(core::Ray_Context const& ctx, f32 u) const noexcept -> Emitter_Interaction;
    auto sample_infinite(core::Ray_Context const& ctx, f32 u) const noexcept -> Emitter_Interaction;
    auto pdf(core::Ray_Context const& ctx, u32 idx) const noexcept -> Emitter_Interaction;
};

}
