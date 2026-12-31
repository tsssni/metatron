#include <metatron/render/light/area.hpp>

namespace mttr::render {

auto Area_Light::operator()(core::Ray const& r, fv4 const& lambda) const noexcept -> Light_Interaction {
    // could only be hit by BSDF
    return {};
}

auto Area_Light::sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Light_Interaction {
    auto [p, uv, pdf] = shape.sample(ctx, {u[0], u[1]}, primitive);
    if (pdf == 0.f) return {};
    return {
        .L = emission(uv, {0.f}, ctx.lambda),
        .wi = core::normalize(p - ctx.r.o),
        .p = p,
        .pdf = pdf,
    };
}

}
