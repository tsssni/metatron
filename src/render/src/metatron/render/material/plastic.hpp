#pragma once
#include <metatron/render/material/interaction.hpp>

namespace mttr::render {

struct Plastic_Bsdf final {
    fv4 reflectance;
    fv4 fresnel_reflectance;
    fv4 eta;

    // https://github.com/tunabrain/tungsten/blob/master/src/core/bsdfs/RoughPlasticBsdf.cpp
    // https://tsssni.github.io/render/1733816209202-pbrt-v4-episode-9/#%E5%A1%91%E6%96%99bsdf
    [[mttr::device]] auto operator()(fv3 const& wo, fv3 const& wi) const noexcept -> Bsdf_Interaction;
    [[mttr::device]] auto sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Bsdf_Interaction;
};

struct Plastic_Material final {
    Spectrum_Texture reflectance;
    Spectrum_Texture eta;
    Spectrum_Texture emission;

    Vector_Texture normal;
    Vector_Texture bump;

    [[mttr::device]] auto sample(
        core::Ray_Context const& ctx,
        Shape_Interaction const& intr, fv4 const& duvdxy
    ) const noexcept -> Material_Interaction<Plastic_Bsdf>;
};

struct Rough_Plastic_Bsdf final {
    fv4 reflectance;
    fv4 fresnel_reflectance;
    fv4 eta;
    fv2 alpha;

    // https://github.com/tunabrain/tungsten/blob/master/src/core/bsdfs/RoughPlasticBsdf.cpp
    // https://tsssni.github.io/render/1733816209202-pbrt-v4-episode-9/#%E5%A1%91%E6%96%99bsdf
    [[mttr::device]] auto operator()(fv3 const& wo, fv3 const& wi) const noexcept -> Bsdf_Interaction;
    [[mttr::device]] auto sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Bsdf_Interaction;
};

struct Rough_Plastic_Material final {
    Spectrum_Texture reflectance;
    Spectrum_Texture eta;
    Spectrum_Texture emission;

    Vector_Texture alpha;
    Vector_Texture normal;
    Vector_Texture bump;

    [[mttr::device]] auto sample(
        core::Ray_Context const& ctx,
        Shape_Interaction const& intr, fv4 const& duvdxy
    ) const noexcept -> Material_Interaction<Rough_Plastic_Bsdf>;
};

}
