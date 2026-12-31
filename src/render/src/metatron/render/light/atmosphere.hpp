#pragma once
#include <metatron/render/light/environment.hpp>
#include <metatron/core/infra/command.hpp>

namespace mttr::render {

struct Atmosphere_Light final {
    struct Descriptor final {
        fv2 direction{};
        f32 turbidity = 1.0f;
        f32 albedo = 0.2f;
        f32 aperture = 0.009351474132185619f;
        f32 temperature = 6504.f;
        f32 intensity = 1.f;
        uv2 size{2048u, 2048u};
        Spectrum r{};
        Spectrum g{};
        Spectrum b{};
        Color_Space const* color_space{};
    };

    Environment_Light env{};

    Atmosphere_Light(Descriptor const& d, core::recorder& recorder) noexcept;

    // Hosek atmosphere model: https://cgg.mff.cuni.cz/projects/SkylightModelling/
    // binary data: https://github.com/mitsuba-renderer/mitsuba-data/tree/master/sunsky/output
    [[mttr::device]] auto operator()(core::Ray const& r, fv4 const& lambda) const noexcept -> Light_Interaction;
    [[mttr::device]] auto sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Light_Interaction;
};

}
