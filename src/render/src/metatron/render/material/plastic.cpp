#include <metatron/render/material/plastic.hpp>
#include <metatron/render/material/bsdf.hpp>
#include <metatron/core/distribution/sphere.hpp>
#include <metatron/core/math/polynomial.hpp>
#include <metatron/core/math/sphere.hpp>
#include <tuple>

namespace mttr::render {

namespace {

auto fresnel_diffuse(f32 inv_eta) noexcept -> f32 {
    auto f = core::polynomial(inv_eta, fv<6>{0.919317f, -3.4793f, 6.75335f, -7.80989f, 4.98554f, -1.36881f});
    return core::saturate(1.f - core::pow<2>(inv_eta) * (1.f - f));
}

auto plastic_diffuse(
    fv4 const& reflectance, fv4 const& fresnel_reflectance,
    fv4 const& eta, fv3 const& wi, fv4 const& Fo
) noexcept -> std::tuple<fv4, f32> {
    auto Fi = fresnel(core::unit_to_cos_theta(wi), eta);
    auto pdf = core::Cosine_Hemisphere_Distribution{}.pdf(core::unit_to_cos_theta(wi));
    auto f = (1.f - Fi) * (1.f - Fo) / (core::pi * core::pow<2>(eta)) * (reflectance / (1.f - reflectance * fresnel_reflectance));
    return {f, (1.f - Fo[0]) * pdf};
}

}

auto Plastic_Bsdf::operator()(fv3 const& wo, fv3 const& wi) const noexcept -> Bsdf_Interaction {
    if (false
        || core::abs(wo[1]) < core::epsilon<f32>
        || core::abs(wi[1]) < core::epsilon<f32>
        || -wo[1] * wi[1] <= 0.f
        || wi[1] <= 0.f) return {};

    auto Fo = fresnel(core::unit_to_cos_theta(-wo), eta);
    auto [f, pdf] = plastic_diffuse(reflectance, fresnel_reflectance, eta, wi, Fo);
    return {.f = f, .eta = eta[0], .wi = wi, .pdf = pdf};
}

auto Plastic_Bsdf::sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Bsdf_Interaction {
    auto wo = ctx.r.d;
    auto Fo = fresnel(core::unit_to_cos_theta(-wo), eta);

    if (u[0] < Fo[0]) {
        if (core::abs(wo[1]) < core::epsilon<f32>) return {};
        auto wi = core::reflect(wo, fv3{0.f, 1.f, 0.f});
        auto cos_theta_i = core::unit_to_cos_theta(wi);
        if (core::abs(wi[1]) < core::epsilon<f32>) return {};
        return {Fo / core::abs(cos_theta_i), eta[0], wi, Fo[0], Bsdf_Flags::specular};
    }

    auto distr = core::Cosine_Hemisphere_Distribution{};
    auto wi = distr.sample({u[1], u[2]});
    if (core::abs(wi[1]) < core::epsilon<f32>) return {};
    auto [f, pdf] = plastic_diffuse(reflectance, fresnel_reflectance, eta, wi, Fo);
    return {f, eta[0], wi, pdf};
}

auto Plastic_Material::sample(
    core::Ray_Context const& ctx,
    Shape_Interaction const& intr, fv4 const& duvdxy
) const noexcept -> Material_Interaction<Plastic_Bsdf> {
    auto uv = intr.uv;
    auto reflectance = this->reflectance ? this->reflectance(uv, duvdxy, ctx.lambda) : fv4{0.f};
    auto eta = this->eta ? this->eta(uv, duvdxy, ctx.lambda) : fv4{1.f};
    if (ctx.inside && eta != fv4{0.f}) eta = 1.f / eta;
    auto emission = emit(this->emission, ctx, uv);
    auto normal = perturb(this->bump, this->normal, ctx, intr, duvdxy);
    auto fresnel_reflectance = core::foreach([](f32 e, auto) noexcept -> f32 { return fresnel_diffuse(core::guarded_div(1.f, e)); }, eta);

    return {
        .bsdf = {.reflectance = reflectance, .fresnel_reflectance = fresnel_reflectance, .eta = eta},
        .emission = emission,
        .normal = normal,
    };
}

auto Rough_Plastic_Bsdf::operator()(fv3 const& wo, fv3 const& wi) const noexcept -> Bsdf_Interaction {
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

    auto Fo = fresnel(core::unit_to_cos_theta(-wo), eta);
    auto [f, pdf] = plastic_diffuse(reflectance, fresnel_reflectance, eta, wi, Fo);
    auto F = fresnel(core::dot(-wo, wm), eta);
    if (F[0] > 0.f) {
        auto T = torrance_sparrow(true, F[0], 0.f, F, wo, wi, wm, eta, alpha);
        f += T.f;
        pdf += Fo[0] * T.pdf;
    }
    return {.f = f, .eta = eta[0], .wi = wi, .pdf = pdf};
}

auto Rough_Plastic_Bsdf::sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Bsdf_Interaction {
    auto wo = ctx.r.d;
    auto Fo = fresnel(core::unit_to_cos_theta(-wo), eta);

    if (u[0] < Fo[0]) {
        if (core::abs(wo[1]) < core::epsilon<f32>) return {};
        auto wm = sample_vndf(wo, alpha, {u[1], u[2]});
        if (wm[1] < core::epsilon<f32> || core::dot(-wo, wm) < 0.f) return {};

        auto F = fresnel(core::dot(-wo, wm), eta);
        if (F[0] == 0.f) return {};

        auto wi = core::reflect(wo, wm);
        if (core::abs(wi[1]) < core::epsilon<f32> || -wo[1] * wi[1] <= 0.f) return {};

        auto R = torrance_sparrow(true, F[0], 0.f, F, wo, wi, wm, eta, alpha);
        auto [df, dpdf] = plastic_diffuse(reflectance, fresnel_reflectance, eta, wi, Fo);
        R.f += df;
        R.pdf = Fo[0] * R.pdf + dpdf;
        return R;
    }

    auto distr = core::Cosine_Hemisphere_Distribution{};
    auto wi = distr.sample({u[1], u[2]});
    if (core::abs(wi[1]) < core::epsilon<f32>) return {};

    auto [f, pdf] = plastic_diffuse(reflectance, fresnel_reflectance, eta, wi, Fo);
    auto wm = core::normalize<true>(-wo + wi);
    if (wm[1] < 0.f) wm *= -1.f;
    if (core::abs(wm[1]) >= core::epsilon<f32> && core::dot(-wo, wm) >= 0.f && core::dot(wi, wm) >= 0.f) {
        auto F = fresnel(core::dot(-wo, wm), eta);
        auto T = torrance_sparrow(true, F[0], 0.f, F, wo, wi, wm, eta, alpha);
        f += T.f;
        pdf += Fo[0] * T.pdf;
    }
    return {f, eta[0], wi, pdf};
}

auto Rough_Plastic_Material::sample(
    core::Ray_Context const& ctx,
    Shape_Interaction const& intr, fv4 const& duvdxy
) const noexcept -> Material_Interaction<Rough_Plastic_Bsdf> {
    auto uv = intr.uv;
    auto reflectance = this->reflectance ? this->reflectance(uv, duvdxy, ctx.lambda) : fv4{0.f};
    auto eta = this->eta ? this->eta(uv, duvdxy, ctx.lambda) : fv4{1.f};
    if (ctx.inside && eta != fv4{0.f}) eta = 1.f / eta;
    auto alpha = core::max(this->alpha ? fv2{this->alpha(uv, duvdxy)} : fv2{0.f}, fv2{1e-4f});
    auto emission = emit(this->emission, ctx, uv);
    auto normal = perturb(this->bump, this->normal, ctx, intr, duvdxy);
    auto fresnel_reflectance = core::foreach([](f32 e, auto) noexcept -> f32 { return fresnel_diffuse(core::guarded_div(1.f, e)); }, eta);

    return {
        .bsdf = {.reflectance = reflectance, .fresnel_reflectance = fresnel_reflectance, .eta = eta, .alpha = alpha},
        .emission = emission,
        .normal = normal,
    };
}

}
