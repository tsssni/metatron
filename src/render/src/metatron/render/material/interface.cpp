#include <metatron/render/material/interface.hpp>

namespace mttr::render {

auto Interface_Bsdf::operator()(fv3 const& wo, fv3 const& wi) const noexcept -> Bsdf_Interaction {
    return {fv4{1.f}, fv4{1.f}, wo, 1.f, Bsdf_Flags::interface};
}

auto Interface_Bsdf::sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Bsdf_Interaction {
    return {fv4{1.f}, fv4{1.f}, ctx.r.d, 1.f, Bsdf_Flags::interface};
}

auto Interface_Material::sample(
    core::Ray_Context const& ctx,
    Shape_Interaction const& intr, fv4 const& duvdxy
) const noexcept -> Material_Interaction<Interface_Bsdf> {
    return {
        .bsdf = Interface_Bsdf{},
        .emission = fv4{0.f},
        .normal = intr.n,
    };
}

}
