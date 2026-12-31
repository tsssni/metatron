#include <metatron/render/material/bsdf.hpp>
#include <metatron/render/spectra/spectrum.hpp>
#include <metatron/core/distribution/sphere.hpp>
#include <metatron/core/infra/complex.hpp>
#include <metatron/core/math/sphere.hpp>
#include <metatron/core/stl/concept.hpp>

namespace mttr::render {

auto lambert(f32 reflectance) noexcept -> f32 {
    return reflectance / core::pi;
}

auto lambert(fv4 const& reflectance) noexcept -> fv4 {
    return reflectance / core::pi;
}

auto fresnel(f32 cos_theta_i, f32 eta) noexcept -> f32 {
    cos_theta_i = core::clamp(cos_theta_i, -1.f, 1.f);
    auto sin2_theta_i = core::max(0.f, 1.f - cos_theta_i * cos_theta_i);
    auto sin2_theta_t = sin2_theta_i / (eta * eta);
    if (sin2_theta_t >= 1.f) return 1.f;
    auto cos_theta_t = core::pow<1, 2>(1.f - sin2_theta_t);
    auto r_parl = core::guarded_div(eta * cos_theta_i - cos_theta_t, eta * cos_theta_i + cos_theta_t);
    auto r_perp = core::guarded_div(cos_theta_i - eta * cos_theta_t, cos_theta_i + eta * cos_theta_t);
    return (core::pow<2>(r_parl) + core::pow<2>(r_perp)) / 2.f;
}

auto fresnel(f32 cos_theta_i, fv4 const& eta) noexcept -> fv4 {
    return core::foreach([&](f32 e, auto) { return fresnel(cos_theta_i, e); }, eta);
}

auto fresnel(f32 cos_theta_i, f32 eta, f32 k) noexcept -> f32 {
    cos_theta_i = core::clamp(cos_theta_i, -1.f, 1.f);
    auto F = [cos_theta_i](auto eta) {
        using T = decltype(eta);
        auto constexpr is_complex = std::same_as<T, fc>;

        auto sin2_theta_i = core::max(0.f, 1.f - cos_theta_i * cos_theta_i);
        auto sin2_theta_t = sin2_theta_i / (eta * eta);
        if constexpr (!is_complex) {
            if (sin2_theta_t >= 1.f) return 1.f;
        }
        auto cos_theta_t = core::pow<1, 2>(1.f - sin2_theta_t);

        if constexpr (is_complex) {
            auto conductive = eta.i > core::epsilon<f32>;
            if (!conductive && sin2_theta_t.r >= 1.f) return 1.f;
        }

        auto r_parl = core::guarded_div(eta * cos_theta_i - cos_theta_t, eta * cos_theta_i + cos_theta_t);
        auto r_perp = core::guarded_div(cos_theta_i - eta * cos_theta_t, cos_theta_i + eta * cos_theta_t);
        if constexpr (is_complex) return (core::norm(r_parl) + core::norm(r_perp)) / 2.f;
        else return (core::pow<2>(r_parl) + core::pow<2>(r_perp)) / 2.f;
    };

    if (k > core::epsilon<f32>) {
        auto eta_k = fc{eta, k};
        return F(eta_k);
    } else {
        return F(eta);
    }
}

auto fresnel(f32 cos_theta_i, fv4 const& eta, fv4 const& k) noexcept -> fv4 {
    return visit([&](f32 eta, f32 k, auto) { return fresnel(cos_theta_i, eta, k); }, eta, k);
}

auto lambda(fv3 const& wo, f32 alpha_u, f32 alpha_v) noexcept -> f32 {
    if (core::abs(wo[1]) < core::epsilon<f32>) return 0x1p60f;
    auto cos2_theta = core::unit_to_cos2_theta(wo);
    auto a2 = (core::pow<2>(wo[0] * alpha_u) + core::pow<2>(wo[2] * alpha_v)) / cos2_theta;
    return (core::pow<1, 2>(1.f + a2) - 1.f) / 2.f;
}

auto smith_mask(fv3 const& wo, f32 alpha_u, f32 alpha_v) noexcept -> f32 {
    return 1.f / (1.f + lambda(-wo, alpha_u, alpha_v));
}

auto smith_shadow(fv3 const& wo, fv3 const& wi, f32 alpha_u, f32 alpha_v) noexcept -> f32 {
    return 1.f / (1.f + lambda(-wo, alpha_u, alpha_v) + lambda(wi, alpha_u, alpha_v));
}

auto trowbridge_reitz(fv3 const& wm, f32 alpha_u, f32 alpha_v) noexcept -> f32 {
    auto cos2_theta = core::unit_to_cos2_theta(wm);
    auto cos4_theta = core::pow<2>(cos2_theta);
    if (cos4_theta < core::epsilon<f32>) return 0.f;
    auto tan2_theta = core::unit_to_sin2_theta(wm) / cos2_theta;

    auto cos_phi = core::unit_to_cos_phi(wm);
    auto sin_phi = core::unit_to_sin_phi(wm);
    auto e = tan2_theta * (0.f + core::pow<2>(cos_phi / alpha_u) + core::pow<2>(sin_phi / alpha_v));

    return 1.f / (core::pi * alpha_u * alpha_v * cos4_theta * core::pow<2>(1.f + e));
}

auto visible_trowbridge_reitz(fv3 const& wo, fv3 const& wm, f32 alpha_u, f32 alpha_v) noexcept -> f32 {
    return 1.f
        * trowbridge_reitz(wm, alpha_u, alpha_v)
        * smith_mask(-wo, alpha_u, alpha_v)
        * core::abs(core::dot(-wo, wm))
        / core::abs(core::unit_to_cos_theta(-wo));
}

auto sample_vndf(fv3 const& wo, fv2 const& alpha, fv2 const& u) noexcept -> fv3 {
    auto wy = core::normalize(-wo * fv3{alpha[0], 1.f, alpha[1]});
    auto wx = wy[1] < 1.f - core::epsilon<f32> ? core::normalize(core::cross(wy, fv3{0.f, 1.f, 0.f})) : fv3{1.f, 0.f, 0.f};
    auto wz = core::cross(wx, wy);

    // use polar disk distribution to fetch more samples near center
    auto distr = core::Polar_Disk_Distribution{};
    auto sample_p = distr.sample(u);
    auto sample_h = core::pow<1, 2, true>(1.f - core::pow<2>(sample_p[0]));
    sample_p[1] = (1.f + wy[1]) / 2.f * sample_p[1] + (1.f - wy[1]) * sample_h / 2.f;

    auto sample_y = core::pow<1, 2, true>(1.f - core::dot(sample_p, sample_p));
    auto wm = sample_p[0] * wx + sample_y * wy + sample_p[1] * wz;
    // normal transformation with inverse transposed matrix
    return core::normalize<true>(wm * fv3{alpha[0], 1.f, alpha[1]});
}

auto torrance_sparrow(
    bool reflective, f32 pr, f32 pt,
    fv4 const& F,
    fv3 const& wo, fv3 const& wi, fv3 const& wm,
    fv4 const& eta, fv2 const& alpha
) noexcept -> Bsdf_Interaction {
    auto D = trowbridge_reitz(wm, alpha[0], alpha[1]);
    auto G = smith_shadow(wo, wi, alpha[0], alpha[1]);
    auto cos_theta_o = core::unit_to_cos_theta(-wo);
    auto cos_theta_i = core::unit_to_cos_theta(wi);
    auto cos_theta_om = core::dot(-wo, wm);
    auto cos_theta_im = core::dot(wi, wm);

    if (core::abs(cos_theta_om) <= core::minv<f32>) return {};

    auto f = F;
    auto pdf = 1.f;
    auto denom = 0.f;
    if (reflective) {
        f = F * D * G / core::abs(4.f * cos_theta_o * cos_theta_i);
        pdf = visible_trowbridge_reitz(wo, wm, alpha[0], alpha[1]) / (4.f * core::abs(cos_theta_om)) * pr / (pr + pt);
    } else {
        denom = core::pow<2>(cos_theta_im + cos_theta_om / eta[0]);
        if (denom <= core::minv<f32>) return {};
        f = (1.f - F) * D * G * core::abs(cos_theta_om * cos_theta_im) / (denom * core::abs(cos_theta_i * cos_theta_o) * core::pow<2>(eta[0]));
        pdf = visible_trowbridge_reitz(wo, wm, alpha[0], alpha[1]) * core::abs(cos_theta_im) / denom * pt / (pr + pt);
    }

    if (pdf < core::epsilon<f32>) return {};
    return {f, eta[0], wi, pdf};
}

}
