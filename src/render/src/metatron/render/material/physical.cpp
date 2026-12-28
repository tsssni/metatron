#include <metatron/render/material/physical.hpp>
#include <metatron/render/material/bsdf.hpp>
#include <metatron/core/distribution/sphere.hpp>
#include <metatron/core/math/polynomial.hpp>
#include <metatron/core/stl/concept.hpp>
#include <metatron/core/stl/print.hpp>

namespace mttr::render {

namespace {

auto fresnel_diffuse(f32 inv_eta) noexcept -> f32 {
    auto f = core::polynomial(inv_eta, fv<6>{0.919317f, -3.4793f, 6.75335f, -7.80989f, 4.98554f, -1.36881f});
    return core::saturate(1.f - core::pow<2>(inv_eta) * (1.f - f));
}

auto plastic_diffuse(Physical_Bsdf const& b, fv3 const& wi, fv4 const& Fo) noexcept -> std::tuple<fv4, f32> {
    auto Fi = fresnel(core::unit_to_cos_theta(wi), b.eta, b.k);
    auto pdf = core::Cosine_Hemisphere_Distribution{}.pdf(core::unit_to_cos_theta(wi));
    auto f = (1.f - Fi) * (1.f - Fo) / (core::pi * core::pow<2>(b.eta)) * (b.reflectance / (1.f - b.reflectance * b.fresnel_reflectance));
    return {f, (1.f - Fo[0]) * pdf};
}

}

auto Physical_Bsdf::operator()(fv3 const& wo, fv3 const& wi) const noexcept -> Bsdf_Interaction {
    auto specular = type != Type::lambertian && (alpha[0] == 0.f || alpha[1] == 0.f);
    if ((type != Type::plastic && specular) || core::abs(wo[1]) < core::epsilon<f32> || core::abs(wi[1]) < core::epsilon<f32>) return {};

    auto reflected = -wo[1] * wi[1] > 0.f;
    auto forward = wi[1] > 0.f;
    auto wm = core::normalize<true>(reflected ? -wo + wi : -wo + wi * eta[0]);
    if (wm[1] < 0.f) wm *= -1.f;
    if (false
        || (type != Type::dielectric && (!reflected || !forward))
        || core::abs(wm[1]) < core::epsilon<f32>
        || core::dot(-wo, wm) < 0.f
        || core::dot((reflected ? 1.f : -1.f) * wi, wm) < 0.f) return {};

    if (type == Type::lambertian) return {
        .f = lambert(reflectance),
        .eta = eta,
        .wi = wi,
        .pdf = core::Cosine_Hemisphere_Distribution{}.pdf(core::unit_to_cos_theta(wi)),
    };

    auto R = Bsdf_Interaction{.f = fv4{0}, .eta = eta, .wi = wi, .pdf = 0};
    auto Fo = type != Type::plastic ? fv4{1.f} : fresnel(core::unit_to_cos_theta(-wo), eta, k);

    if (type == Type::plastic) {
        auto [f, pdf] = plastic_diffuse(*this, wi, Fo);
        R.f = f;
        R.pdf = pdf;
    }

    if (type != Type::plastic || !specular) {
        auto F = fresnel(core::dot(-wo, wm), eta, k);
        auto reflective = type != Type::dielectric || eta != fv4{1.f};
        auto transmissive = type == Type::dielectric;
        auto pr = F[0] * reflective;
        auto pt = (1.f - F[0]) * transmissive;
        if (pr == 0.f && pt == 0.f) return {};

        auto T = torrance_sparrow(reflected, pr, pt, F, wo, wi, wm, eta, alpha);
        R.f += T.f;
        R.pdf += Fo[0] * T.pdf;
    }

    return R;
}

auto Physical_Bsdf::sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Bsdf_Interaction {
    auto wo = ctx.r.d;
    auto specular = type != Type::lambertian && (alpha[0] == 0.f || alpha[1] == 0.f);
    auto reflective = type != Type::dielectric || eta != fv4{1.f};
    auto transmissive = type == Type::dielectric;
    auto Fo = (!specular && type != Type::plastic) ? fv4{0.f} : fresnel(core::unit_to_cos_theta(-wo), eta, k);

    if (specular && (type != Type::plastic || u[0] < Fo[0])) {
        auto wm = fv3{0.f, 1.f, 0.f};
        auto cos_theta_o = core::unit_to_cos_theta(-wo);
        if (core::abs(wo[1]) < core::epsilon<f32>) return {};

        auto pr = Fo[0] * reflective;
        auto pt = (1.f - Fo[0]) * transmissive;
        if (pr == 0.f && pt == 0.f) return {};

        auto reflected = u[0] < pr / (pr + pt);
        auto wi = reflected ? core::reflect(wo, wm) : core::refract(wo, wm, eta[0]);
        auto cos_theta_i = core::unit_to_cos_theta(wi);
        if (core::abs(wi[1]) < core::epsilon<f32>) return {};

        auto pdf = type == Type::plastic ? Fo[0] : (reflected ? pr : pt) / (pr + pt);
        auto f = (reflected ? Fo : (1.f - Fo) / core::pow<2>(eta[0])) / core::abs(cos_theta_i);
        auto out_flags = Bsdf_Flags::specular;
        if (!reflected && !core::constant(eta)) out_flags |= Bsdf_Flags::degraded;
        return {f, eta, wi, pdf, out_flags};
    } else if (type == Type::dielectric || type == Type::conductive || (type == Type::plastic && u[0] < Fo[0])) {
        if (core::abs(wo[1]) < core::epsilon<f32>) return {};

        auto wy = core::normalize(-wo * fv3{alpha[0], 1.f, alpha[1]});
        auto wx = wy[1] < 1.f - core::epsilon<f32> ? core::normalize(core::cross(wy, fv3{0.f, 1.f, 0.f})) : fv3{1.f, 0.f, 0.f};
        auto wz = core::cross(wx, wy);

        // use polar disk distribution to fetch more samples near center
        auto distr = core::Polar_Disk_Distribution{};
        auto sample_p = distr.sample({u[1], u[2]});
        auto sample_h = core::pow<1, 2, true>(1.f - core::pow<2>(sample_p[0]));
        sample_p[1] = (1.f + wy[1]) / 2.f * sample_p[1] + (1.f - wy[1]) * sample_h / 2.f;

        auto sample_y = core::pow<1, 2, true>(1.f - core::dot(sample_p, sample_p));
        auto wm = sample_p[0] * wx + sample_y * wy + sample_p[1] * wz;
        // normal transformation with inverse transposed matrix
        wm = core::normalize<true>(wm * fv3{alpha[0], 1.f, alpha[1]});
        if (wm[1] < core::epsilon<f32> || core::dot(-wo, wm) < 0.f) return {};

        auto F = fresnel(core::dot(-wo, wm), eta, k);
        auto pr = F[0] * reflective;
        auto pt = (1.f - F[0]) * transmissive;
        if (pr == 0.f && pt == 0.f) return {};

        auto reflected = (type == Type::plastic || type == Type::conductive) ? true : u[0] < pr / (pr + pt);
        auto wi = reflected ? core::reflect(wo, wm) : core::refract(wo, wm, eta[0]);
        if (core::abs(wi[1]) < core::epsilon<f32> || reflected != -wo[1] * wi[1] > 0.f) return {};

        auto R = torrance_sparrow(reflected, pr, pt, F, wo, wi, wm, eta, alpha);
        if (type == Type::plastic) {
            auto [df, dpdf] = plastic_diffuse(*this, wi, Fo);
            R.f += df;
            R.pdf = Fo[0] * R.pdf + dpdf;
        }
        if (!reflected && !core::constant(eta)) R.flags |= Bsdf_Flags::degraded;
        return R;
    } else {
        auto distr = core::Cosine_Hemisphere_Distribution{};
        auto wi = distr.sample({u[1], u[2]});
        auto pdf = distr.pdf(wi[1]);
        if (core::abs(wi[1]) < core::epsilon<f32>) return {};

        if (type == Type::lambertian) return {lambert(reflectance), eta, wi, pdf};
        auto [f, dpdf] = plastic_diffuse(*this, wi, Fo);
        pdf = dpdf;
        if (!specular) {
            auto wm = core::normalize<true>(-wo + wi);
            if (wm[1] < 0.f) wm *= -1.f;
            if (core::abs(wm[1]) >= core::epsilon<f32> && core::dot(-wo, wm) >= 0.f && core::dot(wi, wm) >= 0.f) {
                auto F = fresnel(core::dot(-wo, wm), eta, k);
                auto T = torrance_sparrow(true, F[0], 0.f, F, wo, wi, wm, eta, alpha);
                f += T.f;
                pdf += Fo[0] * T.pdf;
            }
        }
        return {f, eta, wi, pdf};
    }
}

auto Physical_Material::sample(
    core::Ray_Context const& ctx,
    Shape_Interaction const& intr, fv4 const& duvdxy
) const noexcept -> Material_Interaction<Physical_Bsdf> {
    auto uv = intr.uv;
    auto guarded_sample = [&]<typename T>(T tex, auto const& fallback) {
        if (!tex) return fallback;
        if constexpr (std::same_as<T, Spectrum_Texture>)
            return tex(uv, duvdxy, ctx.lambda);
        else return tex(uv, duvdxy);
    };
    auto reflectance = guarded_sample(this->reflectance, fv4{2.f});
    auto eta = guarded_sample(this->eta, fv4{0.f});
    auto k = guarded_sample(this->k, fv4{0.f});
    auto emission = emit(this->emission, ctx, uv);
    auto alpha = fv2{guarded_sample(this->alpha, fv4{0.f})};
    auto normal = perturb(this->bump, this->normal, ctx, intr, duvdxy);

    if (ctx.inside && eta != fv4{0.f}) eta = 1.f / eta;
    using Type = Physical_Bsdf::Type;
    auto type = Type{};
    auto based = reflectance == core::saturate(reflectance);
    auto surface = eta != fv4{0.f};
    auto conductive = k != fv4{0.f};

    if (based && !surface && !conductive) type = Type::lambertian;
    else if (!based && surface && !conductive) type = Type::dielectric;
    else if (!based && surface && conductive) type = Type::conductive;
    else if (based && surface && !conductive) type = Type::plastic;

    auto reflect = [](f32 eta, auto) noexcept -> f32 { return fresnel_diffuse(core::guarded_div(1.f, eta)); };
    auto fresnel_reflectance = type != Type::plastic ? fv4{0.f} : core::foreach(reflect, eta);

    auto flags = Bsdf_Flags{};
    if (type == Type::dielectric && alpha > fv2{0.f}) {
        flags |= Bsdf_Flags::transmissive;
        if (!core::constant(eta)) {
            flags |= Bsdf_Flags::degraded;
            eta = fv4{eta[0]};
        }
    }

    return Material_Interaction<Physical_Bsdf>{
        .bsdf = Physical_Bsdf{
            .reflectance = reflectance,
            .fresnel_reflectance = fresnel_reflectance,
            .eta = eta,
            .k = k,
            .alpha = alpha,
            .type = type,
        },
        .emission = emission,
        .normal = normal,
        .flags = flags,
    };
}

}
