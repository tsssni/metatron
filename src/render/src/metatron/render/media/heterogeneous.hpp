#pragma once
#include <metatron/render/media/henyey-greenstein.hpp>
#include <metatron/render/volume/volume.hpp>
#include <metatron/core/distribution/exponential.hpp>

namespace mtt::render {

struct Heterogeneous_Medium final {
    struct Descriptor final {
        Henyey_Greenstein_Phase_Function phase{};
        Spectrum sigma_a{};
        Spectrum sigma_s{};
        uzv3 dimensions{64};
        Volume density{};
        Volume temperature{};
    };

    Henyey_Greenstein_Phase_Function phase;
    Spectrum sigma_a;
    Spectrum sigma_s;
    Uniform_Volume majorant;
    Volume density;
    Volume temperature;

    Heterogeneous_Medium(Descriptor const& d, core::recorder& recorder) noexcept;

    struct Iterator final {
        Heterogeneous_Medium const* medium;

        fv4 lambda;
        fv4 sigma_a;
        fv4 sigma_s;
        fv4 sigma_maj;
        fv4 transmittance = {1.f};

        core::Ray r;

        iv3 cell;
        iv3 offset;

        f32 t_max;
        f32 t_cell;
        f32 t_boundary;
        f32 t_transmitted;
        f32 u;

        Iterator(Heterogeneous_Medium const& m, core::Ray_Context const& ctx, f32 t) noexcept;

        auto march(f32 uu) noexcept -> Medium_Interaction<Henyey_Greenstein_Phase_Function>;

    private:
        auto update_majorant(f32 t) noexcept -> void;
        auto update_transmittance(f32 t) noexcept -> void;
    };

    auto begin(core::Ray_Context const& ctx, f32 t_max) const noexcept -> Iterator;
};

}
