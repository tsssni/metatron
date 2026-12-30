#pragma once
#include <metatron/render/material/conductor.hpp>
#include <metatron/render/material/dielectric.hpp>
#include <metatron/render/material/interface.hpp>
#include <metatron/render/material/lambertian.hpp>
#include <metatron/render/material/plastic.hpp>
#include <metatron/core/stl/concept.hpp>

namespace mttr::render {

template<typename T>
concept Surfaced = requires(
    T const& t,
    core::Ray_Context const& ctx,
    Shape_Interaction const& intr, fv4 const& duvdxy
) {
    { t.sample(ctx, intr, duvdxy) } noexcept;
    requires Scattering<decltype(t.sample(ctx, intr, duvdxy).bsdf)>;
};

using Material = core::protocol<
    Lambertian_Material,
    Dielectric_Material,
    Rough_Dielectric_Material,
    Conductor_Material,
    Rough_Conductor_Material,
    Plastic_Material,
    Rough_Plastic_Material,
    Interface_Material
>;

}
