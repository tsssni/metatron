#pragma once
#include <metatron/render/material/interaction.hpp>

namespace mttr::render {

struct Interface_Bsdf final {
    [[mttr::device]] auto operator()(fv3 const& wo, fv3 const& wi) const noexcept -> Bsdf_Interaction;
    [[mttr::device]] auto sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Bsdf_Interaction;
};

struct Interface_Material final {
    [[mttr::device]] auto sample(
        core::Ray_Context const& ctx,
        Shape_Interaction const& intr, fv4 const& duvdxy
    ) const noexcept -> Material_Interaction<Interface_Bsdf>;
};

}
