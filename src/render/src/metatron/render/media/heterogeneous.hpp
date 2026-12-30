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
        uv3 dimensions{64};
    };

    Henyey_Greenstein_Phase_Function phase;
    Spectrum sigma_a;
    Spectrum sigma_s;
    Volume density;
    Uniform_Volume majorant;

    Heterogeneous_Medium(Descriptor const& d, core::recorder& recorder) noexcept;

    struct Iterator final {
        fv4 lambda;
        fv4 sigma_a;
        fv4 sigma_s;

        Heterogeneous_Medium const* medium;
        core::Ray r;

        iv3 cell;
        iv3 offset;

        f32 majorant;
        f32 t_max;
        f32 t_cell;
        f32 t_boundary;

        [[mttr::device]] Iterator(Heterogeneous_Medium const& m, core::Ray_Context const& ctx, f32 t) noexcept;

        [[mttr::device]] auto march(f32 u) noexcept -> Medium_Interaction<Henyey_Greenstein_Phase_Function>;

    private:
        auto update_majorant() noexcept -> void;
    };

    [[mttr::device]] auto begin(core::Ray_Context const& ctx, f32 t_max) const noexcept -> Iterator;
};

struct Blackbody_Medium final {
    struct Descriptor final {
        Henyey_Greenstein_Phase_Function phase{};
        Spectrum sigma_a{};
        Spectrum sigma_s{};
        Volume density{};
        Volume temperature{};
        uv3 dimensions{64};
        uv3 size{16};
    };

    Heterogeneous_Medium base;
    Volume temperature;
    Uniform_Volume power;

    Blackbody_Medium(Descriptor const& d, core::recorder& recorder) noexcept;

    struct Iterator final {
        Heterogeneous_Medium::Iterator base;
        Volume const* temperature;

        [[mttr::device]] auto march(f32 u) noexcept -> Medium_Interaction<Henyey_Greenstein_Phase_Function>;
    };

    [[mttr::device]] auto begin(core::Ray_Context const& ctx, f32 t_max) const noexcept -> Iterator;
    [[mttr::device]] auto sample(core::Ray_Context const& ctx, fv3 const& u, usize idx) const noexcept -> Medium_Interaction<Henyey_Greenstein_Phase_Function>;
};

}
