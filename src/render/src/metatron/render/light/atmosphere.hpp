#pragma once
#include <metatron/render/light/interaction.hpp>
#include <metatron/core/distribution/piecewise.hpp>
#include <metatron/core/infra/command.hpp>
#include <metatron/core/infra/image.hpp>

namespace mttr::render {

struct Atmosphere_Light final {
    struct Descriptor final {
        fv2 direction{};
        f32 radius = 6360e3f;
        f32 height = 100e3f;
        f32 altitude = 0.f;
        f32 air = 1.f;
        f32 turbidity = 1.f;
        f32 ozone = 1.f;
        f32 albedo = 0.2f;
        f32 aperture = 0.009351474132185619f;
        f32 temperature = 6504.f;
        f32 intensity = 1.f;
        uv2 size{1024u, 1024u};
    };

    ft3 sky{};
    core::Piecewise_Distribution distr{};
    f32 horizon = -0.001f;

    Atmosphere_Light() noexcept = default;
    Atmosphere_Light(Descriptor const& d, core::recorder& recorder) noexcept;

    [[mttr::device]] auto operator()(core::Ray const& r, fv4 const& lambda) const noexcept -> Light_Interaction;
    [[mttr::device]] auto sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Light_Interaction;
};

}
