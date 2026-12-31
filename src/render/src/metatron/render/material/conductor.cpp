#include <metatron/render/material/conductor.hpp>
#include <metatron/render/material/bsdf.hpp>
#include <metatron/core/math/sphere.hpp>

namespace mttr::render {

auto Conductor_Bsdf::operator()(fv3 const& wo, fv3 const& wi) const noexcept -> Bsdf_Interaction {
    return {};
}

auto Conductor_Bsdf::sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Bsdf_Interaction {
    auto wo = ctx.r.d;
    if (core::abs(wo[1]) < core::epsilon<f32>) return {};

    auto Fo = fresnel(core::unit_to_cos_theta(-wo), eta, k);
    if (Fo[0] == 0.f) return {};

    auto wi = core::reflect(wo, fv3{0.f, 1.f, 0.f});
    auto cos_theta_i = core::unit_to_cos_theta(wi);
    if (core::abs(wi[1]) < core::epsilon<f32>) return {};

    return {Fo / core::abs(cos_theta_i), eta[0], wi, 1.f, Bsdf_Flags::specular};
}

auto Conductor_Material::sample(
    core::Ray_Context const& ctx,
    Shape_Interaction const& intr, fv4 const& duvdxy
) const noexcept -> Material_Interaction<Conductor_Bsdf> {
    auto uv = intr.uv;
    auto eta = this->eta ? this->eta(uv, duvdxy, ctx.lambda) : fv4{1.f};
    if (ctx.inside && eta != fv4{0.f}) eta = 1.f / eta;
    auto k = this->k ? this->k(uv, duvdxy, ctx.lambda) : fv4{0.f};
    auto emission = emit(this->emission, ctx, uv);
    auto normal = perturb(this->bump, this->normal, ctx, intr, duvdxy);

    return {
        .bsdf = {.eta = eta, .k = k},
        .emission = emission,
        .normal = normal,
    };
}

auto Rough_Conductor_Bsdf::operator()(fv3 const& wo, fv3 const& wi) const noexcept -> Bsdf_Interaction {
    if (false
        || core::abs(wo[1]) < core::epsilon<f32>
        || core::abs(wi[1]) < core::epsilon<f32>
        || -wo[1] * wi[1] <= 0.f
        || wi[1] <= 0.f) return {};

    auto wm = core::normalize<true>(-wo + wi);
    if (wm[1] < 0.f) wm *= -1.f;
    if (false
        || core::abs(wm[1]) < core::epsilon<f32>
        || core::dot(-wo, wm) < 0.f
        || core::dot(wi, wm) < 0.f) return {};

    auto F = fresnel(core::dot(-wo, wm), eta, k);
    if (F[0] == 0.f) return {};

    return torrance_sparrow(true, F[0], 0.f, F, wo, wi, wm, eta, alpha);
}

auto Rough_Conductor_Bsdf::sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Bsdf_Interaction {
    auto wo = ctx.r.d;
    if (core::abs(wo[1]) < core::epsilon<f32>) return {};

    auto wm = sample_vndf(wo, alpha, {u[1], u[2]});
    if (wm[1] < core::epsilon<f32> || core::dot(-wo, wm) < 0.f) return {};

    auto F = fresnel(core::dot(-wo, wm), eta, k);
    if (F[0] == 0.f) return {};

    auto wi = core::reflect(wo, wm);
    if (core::abs(wi[1]) < core::epsilon<f32> || -wo[1] * wi[1] <= 0.f) return {};

    return torrance_sparrow(true, F[0], 0.f, F, wo, wi, wm, eta, alpha);
}

auto Rough_Conductor_Material::sample(
    core::Ray_Context const& ctx,
    Shape_Interaction const& intr, fv4 const& duvdxy
) const noexcept -> Material_Interaction<Rough_Conductor_Bsdf> {
    auto uv = intr.uv;
    auto eta = this->eta ? this->eta(uv, duvdxy, ctx.lambda) : fv4{1.f};
    if (ctx.inside && eta != fv4{0.f}) eta = 1.f / eta;
    auto k = this->k ? this->k(uv, duvdxy, ctx.lambda) : fv4{0.f};
    auto alpha = core::max(this->alpha ? fv2{this->alpha(uv, duvdxy)} : fv2{0.f}, fv2{1e-4f});
    auto emission = emit(this->emission, ctx, uv);
    auto normal = perturb(this->bump, this->normal, ctx, intr, duvdxy);

    return {
        .bsdf = {.eta = eta, .k = k, .alpha = alpha},
        .emission = emission,
        .normal = normal,
    };
}

}
