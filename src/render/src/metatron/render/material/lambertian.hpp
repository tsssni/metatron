#pragma once
#include <metatron/render/material/interaction.hpp>

namespace mttr::render {

struct Lambertian_Bsdf final {
    fv4 reflectance;

    [[mttr::device]] auto operator()(fv3 const& wo, fv3 const& wi) const noexcept -> Bsdf_Interaction;
    [[mttr::device]] auto sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Bsdf_Interaction;
};

struct Lambertian_Material final {
    Spectrum_Texture reflectance;
    Spectrum_Texture emission;

    Vector_Texture normal;
    Vector_Texture bump;

    [[mttr::device]] auto sample(
        core::Ray_Context const& ctx,
        Shape_Interaction const& intr, fv4 const& duvdxy
    ) const noexcept -> Material_Interaction<Lambertian_Bsdf>;
};

}
