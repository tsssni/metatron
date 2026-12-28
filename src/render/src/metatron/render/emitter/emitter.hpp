#pragma once
#include <metatron/render/accel/interaction.hpp>
#include <metatron/render/emitter/interaction.hpp>
#include <metatron/core/infra/command.hpp>
#include <metatron/core/math/bounding-box.hpp>
#include <metatron/core/math/cone.hpp>
#include <span>

namespace mttr::render {

struct Light_Bounds final {
    core::Bounding_Box bbox;
    core::Cone cone;
    f32 phi = 0.f;
};

struct Light_Node final {
    Light_Bounds bounds;
    u32 left = 0u;
    u32 right = core::maxv<u32>;
};

struct Emitter final {
    core::span<buf<Area_Light>> areas;
    core::span<buf<Volume_Light>> volumes;
    core::span<buf<Radiator>> lights;
    core::span<buf<Light_Node>> nodes;
    core::span<buf<u64>> trails;

    Emitter(
        std::span<Radiator> radiators,
        core::span<twinv<Divider>> dividers,
        core::recorder& recorder
    ) noexcept;

    [[mttr::device]] auto sample(core::Ray_Context const& ctx, f32 u) const noexcept -> Emitter_Interaction;
    [[mttr::device]] auto sample_infinite(core::Ray_Context const& ctx, f32 u) const noexcept -> Emitter_Interaction;
    [[mttr::device]] auto pdf(core::Ray_Context const& ctx, u32 idx) const noexcept -> Emitter_Interaction;
};

}
