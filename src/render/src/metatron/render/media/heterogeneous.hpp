#pragma once
#include <metatron/render/media/henyey-greenstein.hpp>
#include <metatron/render/volume/volume.hpp>
#include <metatron/core/distribution/exponential.hpp>

namespace mttr::render {

struct Heterogeneous_Medium final {
    struct Descriptor final {
        Henyey_Greenstein_Phase_Function phase{};
        Spectrum sigma_a{};
        Spectrum sigma_s{};
        Volume density{};
        Volume temperature{};
        uzv3 dimensions{64};
        uzv3 size{16};
    };

    Henyey_Greenstein_Phase_Function phase;
    Spectrum sigma_a;
    Spectrum sigma_s;
    Volume density;
    Volume temperature;
    Uniform_Volume majorant;
    Uniform_Volume power;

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

        [[mttr::device]] Iterator(Heterogeneous_Medium const& m, core::Ray_Context const& ctx, f32 t) noexcept;

        [[mttr::device]] auto march(f32 uu) noexcept -> Medium_Interaction<Henyey_Greenstein_Phase_Function>;

    private:
        auto update_majorant(f32 t) noexcept -> void;
        auto update_transmittance(f32 t) noexcept -> void;
    };

    [[mttr::device]] auto begin(core::Ray_Context const& ctx, f32 t_max) const noexcept -> Iterator;
    [[mttr::device]] auto sample(core::Ray_Context const& ctx, fv3 const& u, usize idx) const noexcept -> Medium_Interaction<Henyey_Greenstein_Phase_Function>;
};

}
