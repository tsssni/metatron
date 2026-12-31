#include <metatron/render/material/dielectric.hpp>
#include <metatron/render/material/bsdf.hpp>
#include <metatron/core/math/sphere.hpp>

namespace mttr::render {

auto Dielectric_Bsdf::operator()(fv3 const& wo, fv3 const& wi) const noexcept -> Bsdf_Interaction {
    return {};
}

auto Dielectric_Bsdf::sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Bsdf_Interaction {
    auto wo = ctx.r.d;
    if (core::abs(wo[1]) < core::epsilon<f32>) return {};

    auto wm = fv3{0.f, 1.f, 0.f};
    auto Fo = fresnel(core::unit_to_cos_theta(-wo), eta);
    auto pr = Fo[0] * (eta != fv4{1.f});
    auto pt = 1.f - Fo[0];
    if (pr == 0.f && pt == 0.f) return {};

    auto reflected = u[0] < pr / (pr + pt);
    auto wi = reflected ? core::reflect(wo, wm) : core::refract(wo, wm, eta[0]);
    auto cos_theta_i = core::unit_to_cos_theta(wi);
    if (core::abs(wi[1]) < core::epsilon<f32>) return {};

    auto pdf = (reflected ? pr : pt) / (pr + pt);
    auto f = (reflected ? Fo : (1.f - Fo) / core::pow<2>(eta[0])) / core::abs(cos_theta_i);
    auto flags = Bsdf_Flags::specular;
    if (!reflected && !core::constant(eta)) flags |= Bsdf_Flags::degraded;
    return {f, eta[0], wi, pdf, flags};
}

auto Dielectric_Material::sample(
    core::Ray_Context const& ctx,
    Shape_Interaction const& intr, fv4 const& duvdxy
) const noexcept -> Material_Interaction<Dielectric_Bsdf> {
    auto uv = intr.uv;
    auto eta = this->eta ? this->eta(uv, duvdxy, ctx.lambda) : fv4{1.f};
    if (ctx.inside && eta != fv4{0.f}) eta = 1.f / eta;
    auto emission = emit(this->emission, ctx, uv);
    auto normal = perturb(this->bump, this->normal, ctx, intr, duvdxy);

    return {
        .bsdf = {.eta = eta},
        .emission = emission,
        .normal = normal,
    };
}

auto Rough_Dielectric_Bsdf::operator()(fv3 const& wo, fv3 const& wi) const noexcept -> Bsdf_Interaction {
    if (core::abs(wo[1]) < core::epsilon<f32> || core::abs(wi[1]) < core::epsilon<f32>) return {};

    auto reflected = -wo[1] * wi[1] > 0.f;
    auto wm = core::normalize<true>(reflected ? -wo + wi : -wo + wi * eta[0]);
    if (wm[1] < 0.f) wm *= -1.f;
    if (false
        || core::abs(wm[1]) < core::epsilon<f32>
        || core::dot(-wo, wm) < 0.f
        || core::dot((reflected ? 1.f : -1.f) * wi, wm) < 0.f) return {};

    auto F = fresnel(core::dot(-wo, wm), eta);
    auto pr = F[0] * (eta != fv4{1.f});
    auto pt = 1.f - F[0];
    if (pr == 0.f && pt == 0.f) return {};

    return torrance_sparrow(reflected, pr, pt, F, wo, wi, wm, eta, alpha);
}

auto Rough_Dielectric_Bsdf::sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Bsdf_Interaction {
    auto wo = ctx.r.d;
    if (core::abs(wo[1]) < core::epsilon<f32>) return {};

    auto wm = sample_vndf(wo, alpha, {u[1], u[2]});
    if (wm[1] < core::epsilon<f32> || core::dot(-wo, wm) < 0.f) return {};

    auto F = fresnel(core::dot(-wo, wm), eta);
    auto pr = F[0] * (eta != fv4{1.f});
    auto pt = 1.f - F[0];
    if (pr == 0.f && pt == 0.f) return {};

    auto reflected = u[0] < pr / (pr + pt);
    auto wi = reflected ? core::reflect(wo, wm) : core::refract(wo, wm, eta[0]);
    if (core::abs(wi[1]) < core::epsilon<f32> || reflected != (-wo[1] * wi[1] > 0.f)) return {};

    auto R = torrance_sparrow(reflected, pr, pt, F, wo, wi, wm, eta, alpha);
    if (!reflected && !core::constant(eta)) R.flags |= Bsdf_Flags::degraded;
    return R;
}

auto Rough_Dielectric_Material::sample(
    core::Ray_Context const& ctx,
    Shape_Interaction const& intr, fv4 const& duvdxy
) const noexcept -> Material_Interaction<Rough_Dielectric_Bsdf> {
    auto uv = intr.uv;
    auto eta = this->eta ? this->eta(uv, duvdxy, ctx.lambda) : fv4{1.f};
    if (ctx.inside && eta != fv4{0.f}) eta = 1.f / eta;
    auto alpha = core::max(this->alpha ? fv2{this->alpha(uv, duvdxy)} : fv2{0.f}, fv2{1e-4f});
    auto emission = emit(this->emission, ctx, uv);
    auto normal = perturb(this->bump, this->normal, ctx, intr, duvdxy);

    auto flags = Bsdf_Flags::transmissive;
    if (!core::constant(eta)) {
        flags |= Bsdf_Flags::degraded;
        eta = fv4{eta[0]};
    }

    return {
        .bsdf = {.eta = eta, .alpha = alpha},
        .emission = emission,
        .normal = normal,
        .flags = flags,
    };
}

}
