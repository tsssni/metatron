#pragma once
#include <metatron/render/media/henyey-greenstein.hpp>
#include <metatron/scene/resource.hpp>

namespace mtt::render {

struct [[mtt::reflection]] Homogeneous_Medium final {
    Henyey_Greenstein_Phase_Function phase;
    Spectrum sigma_a = scene::ref<Spectrum, "/spectra/zero">;
    Spectrum sigma_s = scene::ref<Spectrum, "/spectra/zero">;
    Spectrum sigma_e = scene::ref<Spectrum, "/spectra/zero">;

    struct Iterator final {
        Homogeneous_Medium const* medium;
        core::Ray r;
        fv4 lambda;
        f32 t_max;
        auto march(f32 u) noexcept -> Medium_Interaction<Henyey_Greenstein_Phase_Function>;
    };

    auto begin(
        core::Ray_Context const& ctx, f32 t_max
    ) const noexcept -> Iterator;
};

}
