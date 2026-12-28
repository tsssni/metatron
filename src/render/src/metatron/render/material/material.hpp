#pragma once
#include <metatron/render/material/interface.hpp>
#include <metatron/render/material/physical.hpp>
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

using Material = core::protocol<Physical_Material, Interface_Material>;

}
