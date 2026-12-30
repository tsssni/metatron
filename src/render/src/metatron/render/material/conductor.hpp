#pragma once
#include <metatron/render/material/interaction.hpp>

namespace mttr::render {

struct Conductor_Bsdf final {
    fv4 eta;
    fv4 k;

    // https://pbr-book.org/4ed/Reflection_Models/Conductor_BRDF
    [[mttr::device]] auto operator()(fv3 const& wo, fv3 const& wi) const noexcept -> Bsdf_Interaction;
    [[mttr::device]] auto sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Bsdf_Interaction;
};

struct Conductor_Material final {
    Spectrum_Texture eta;
    Spectrum_Texture k;
    Spectrum_Texture emission;

    Vector_Texture normal;
    Vector_Texture bump;

    [[mttr::device]] auto sample(
        core::Ray_Context const& ctx,
        Shape_Interaction const& intr, fv4 const& duvdxy
    ) const noexcept -> Material_Interaction<Conductor_Bsdf>;
};

struct Rough_Conductor_Bsdf final {
    fv4 eta;
    fv4 k;
    fv2 alpha;

    // https://pbr-book.org/4ed/Reflection_Models/Conductor_BRDF
    [[mttr::device]] auto operator()(fv3 const& wo, fv3 const& wi) const noexcept -> Bsdf_Interaction;
    [[mttr::device]] auto sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Bsdf_Interaction;
};

struct Rough_Conductor_Material final {
    Spectrum_Texture eta;
    Spectrum_Texture k;
    Spectrum_Texture emission;

    Vector_Texture alpha;
    Vector_Texture normal;
    Vector_Texture bump;

    [[mttr::device]] auto sample(
        core::Ray_Context const& ctx,
        Shape_Interaction const& intr, fv4 const& duvdxy
    ) const noexcept -> Material_Interaction<Rough_Conductor_Bsdf>;
};

}
