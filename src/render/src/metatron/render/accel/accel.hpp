#pragma once
#include <metatron/render/accel/interaction.hpp>
#include <metatron/scene/scene.hpp>
#include <vector>

namespace mtt::render {

struct [[mtt::reflection]] Acceleration final {
    core::tlas tlas;
    std::vector<core::blas> blas;
    buf<Divider const*> dividers;
    buf<u32> instances;

    Acceleration(
        scene::Scene::View<Divider> scene = {},
        core::recorder& recorder = scene::ext<core::recorder&>
    ) noexcept;

    auto operator()(
        core::Ray const& r,
        Accel_Flags flags, fv2 const& range
    ) const noexcept -> Accel_Interaction;
};

}
