#pragma once
#include <metatron/render/material/interaction.hpp>

namespace mttr::render {

struct Dielectric_Bsdf final {
    fv4 eta;

    // https://pbr-book.org/4ed/Reflection_Models/Dielectric_BSDF
    [[mttr::device]] auto operator()(fv3 const& wo, fv3 const& wi) const noexcept -> Bsdf_Interaction;
    [[mttr::device]] auto sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Bsdf_Interaction;
};

struct Dielectric_Material final {
    Spectrum_Texture eta;
    Spectrum_Texture emission;

    Vector_Texture normal;
    Vector_Texture bump;

    [[mttr::device]] auto sample(
        core::Ray_Context const& ctx,
        Shape_Interaction const& intr, fv4 const& duvdxy
    ) const noexcept -> Material_Interaction<Dielectric_Bsdf>;
};

struct Rough_Dielectric_Bsdf final {
    fv4 eta;
    fv2 alpha;

    // https://pbr-book.org/4ed/Reflection_Models/Rough_Dielectric_BSDF
    [[mttr::device]] auto operator()(fv3 const& wo, fv3 const& wi) const noexcept -> Bsdf_Interaction;
    [[mttr::device]] auto sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Bsdf_Interaction;
};

struct Rough_Dielectric_Material final {
    Spectrum_Texture eta;
    Spectrum_Texture emission;

    Vector_Texture alpha;
    Vector_Texture normal;
    Vector_Texture bump;

    [[mttr::device]] auto sample(
        core::Ray_Context const& ctx,
        Shape_Interaction const& intr, fv4 const& duvdxy
    ) const noexcept -> Material_Interaction<Rough_Dielectric_Bsdf>;
};

}
