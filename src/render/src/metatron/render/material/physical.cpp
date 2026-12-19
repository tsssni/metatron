#include <metatron/render/material/physical.hpp>
#include <metatron/render/material/bsdf.hpp>
#include <metatron/core/distribution/sphere.hpp>
#include <metatron/core/stl/concept.hpp>
#include <metatron/core/stl/print.hpp>
#include <metatron/core/stl/thread.hpp>

namespace mtt::render {

namespace {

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
    auto wm = core::normalize(reflected ? -wo + wi : -wo + wi * eta[0]);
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

        auto pdf = (reflected ? pr : pt) / (pr + pt);
        auto f = (reflected ? Fo : (1.f - Fo) / core::pow<2>(eta[0])) / core::abs(cos_theta_i);
        auto out_flags = Bsdf_Flags::specular;
        if (!reflected && !core::constant(eta)) out_flags |= Bsdf_Flags::degraded;
        return {f, eta, wi, pdf, out_flags};
    } else if (type == Type::dielectric || type == Type::conductive || (type == Type::plastic && u[0] < Fo[0])) {
        if (core::abs(wo[1]) < core::epsilon<f32>) return {};

        auto wy = core::normalize(-wo * fv3{alpha[0], 1.f, alpha[1]});
        auto wx = wy[1] < 1.f - core::epsilon<f32> ? core::cross(wy, fv3{0.f, 1.f, 0.f}) : fv3{1.f, 0.f, 0.f};
        auto wz = core::cross(wx, wy);

        // use polar disk distribution to fetch more samples near center
        auto distr = core::Polar_Disk_Distribution{};
        auto sample_p = distr.sample({u[1], u[2]});
        auto sample_h = core::pow<1, 2, true>(1.f - core::pow<2>(sample_p[0]));
        sample_p[1] = (1.f + wy[1]) / 2.f * sample_p[1] + (1.f - wy[1]) * sample_h / 2.f;

        auto sample_y = core::pow<1, 2, true>(1.f - core::dot(sample_p, sample_p));
        auto wm = sample_p[0] * wx + sample_y * wy + sample_p[1] * wz;
        if (core::abs(wm[1]) < core::epsilon<f32> || core::dot(-wo, wm) < 0.f) return {};
        // normal transformation with inverse transposed matrix
        wm = core::normalize(wm * fv3{alpha[0], 1.f, alpha[1]});

        auto F = fresnel(core::dot(-wo, wm), eta, k);
        auto pr = F[0] * reflective;
        auto pt = (1.f - F[0]) * transmissive;
        if (pr == 0.f && pt == 0.f) return {};

        auto reflected = (type == Type::plastic || type == Type::conductive) ? true : u[0] < pr / (pr + pt);
        auto wi = reflected ? core::reflect(wo, wm) : core::refract(wo, wm, eta[0]);
        if (core::abs(wi[1]) < core::epsilon<f32>) return {};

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
            auto wm = core::normalize(-wo + wi);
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

buf<f32> Physical_Material::fresnel_reflectance_table;

auto constexpr fresnel_num_samples = 65536;
auto constexpr fresnel_length = 256;

auto init_physical_material() noexcept -> void {
    Physical_Material::fresnel_reflectance_table = fresnel_length + 1;
    Physical_Material::fresnel_reflectance_table.map();
    core::scheduler::sync_parallel(uzv1{fresnel_length + 1}, [&](auto idx) {
        auto i = idx[0];
        auto integral = 0.0;
        auto eta = i * 3.f / fresnel_length;
        auto f0 = fresnel(0.f, eta, 0.f);
        for (auto i = 1; i <= fresnel_num_samples; ++i) {
            auto cos_theta_2 = f32(i) / f32(fresnel_num_samples);
            auto cos_theta = core::pow<1, 2>(cos_theta_2);
            auto f1 = fresnel(cos_theta, eta, 0.f);
            integral += (f0 + f1) * 0.5f / fresnel_num_samples;
        }
        Physical_Material::fresnel_reflectance_table[i] = integral;
    });
    Physical_Material::fresnel_reflectance_table.unmap();
}

auto Physical_Material::sample(
    core::Ray_Context const& ctx,
    fv2 const& uv, fv4 const& duvdxy
) const noexcept -> Material_Interaction<Physical_Bsdf> {
    auto guarded_sample = [&]<typename T>(T tex, auto const& fallback) {
        if (!tex) return fallback;
        if constexpr (std::same_as<T, Spectrum_Texture>)
            return tex(uv, duvdxy, ctx.lambda);
        else return tex(uv, duvdxy);
    };
    auto reflectance = guarded_sample(this->reflectance, fv4{2.f});
    auto eta = guarded_sample(this->eta, fv4{0.f});
    auto k = guarded_sample(this->k, fv4{0.f});
    auto emission = this->emission ? this->emission(uv, {0.f}, ctx.lambda) : fv4{0.f};

    auto alpha = fv2{guarded_sample(this->alpha, fv4{0.f})};
    auto normal = guarded_sample(this->normal, fv4{0.5f, 0.5f, 1.f, 0.f});

    auto lambda = ctx.lambda;
    auto degraded = true
        && reflectance != core::saturate(reflectance)
        && eta != fv4{0.f} && !core::constant(eta)
        && k == fv4{0.f};

    if (degraded) {
        lambda = fv4{lambda[0]};
        reflectance = fv4{reflectance[0]};
        eta = fv4{eta[0]};
        k = fv4{k[0]};
        emission = fv4{emission[0]};
    }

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
    else {
        core::print("bsdf not physically possible with these attributes:");
        core::print("reflectance: {}", reflectance);
        core::print("eta: {}", eta);
        core::print("k: {}", k);
        core::abort();
    }

    auto reflect = [](auto eta, auto) {
        auto idx = eta / 3.f * fresnel_length;
        auto low = i32(idx);
        auto high = low + 1;
        auto alpha = idx - low;
        return core::lerp(fresnel_reflectance_table[low], fresnel_reflectance_table[high], alpha);
    };
    auto fresnel_reflectance = type != Type::plastic ? fv4{0.f} : core::foreach(reflect, eta);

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
        .normal = core::shrink(normal) * 2.f - 1.f,
    };
}

}
