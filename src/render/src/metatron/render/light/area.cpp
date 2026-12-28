#include <metatron/render/light/area.hpp>

namespace mttr::render {

auto Area_Light::operator()(core::Ray const& r, fv4 const& lambda) const noexcept -> Light_Interaction {
    // could only be hit by BSDF
    return {};
}

auto Area_Light::sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Light_Interaction {
    auto s_intr = shape.sample(ctx, {u[0], u[1]}, primitive);
    if (s_intr.pdf == 0.f) return {};
    return {
        .L = emission(s_intr.uv, {0.f}, ctx.lambda),
        .wi = core::normalize(s_intr.p - ctx.r.o),
        .p = s_intr.p,
        .t = s_intr.t,
        .pdf = s_intr.pdf,
    };
}

}
