#include <metatron/render/material/lambertian.hpp>
#include <metatron/render/material/bsdf.hpp>
#include <metatron/core/distribution/sphere.hpp>

namespace mttr::render {

auto Lambertian_Bsdf::operator()(fv3 const& wo, fv3 const& wi) const noexcept -> Bsdf_Interaction {
    if (false
        || core::abs(wo[1]) < core::epsilon<f32>
        || core::abs(wi[1]) < core::epsilon<f32>
        || -wo[1] * wi[1] <= 0.f
        || wi[1] <= 0.f) return {};

    return {
        .f = lambert(reflectance),
        .eta = fv4{0.f},
        .wi = wi,
        .pdf = core::Cosine_Hemisphere_Distribution{}.pdf(core::unit_to_cos_theta(wi)),
    };
}

auto Lambertian_Bsdf::sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Bsdf_Interaction {
    auto distr = core::Cosine_Hemisphere_Distribution{};
    auto wi = distr.sample({u[1], u[2]});
    auto pdf = distr.pdf(wi[1]);
    if (core::abs(wi[1]) < core::epsilon<f32>) return {};

    return {lambert(reflectance), fv4{0.f}, wi, pdf};
}

auto Lambertian_Material::sample(
    core::Ray_Context const& ctx,
    Shape_Interaction const& intr, fv4 const& duvdxy
) const noexcept -> Material_Interaction<Lambertian_Bsdf> {
    auto uv = intr.uv;
    auto reflectance = this->reflectance ? this->reflectance(uv, duvdxy, ctx.lambda) : fv4{0.f};
    auto emission = emit(this->emission, ctx, uv);
    auto normal = perturb(this->bump, this->normal, ctx, intr, duvdxy);

    return {
        .bsdf = {.reflectance = reflectance},
        .emission = emission,
        .normal = normal,
    };
}

}
