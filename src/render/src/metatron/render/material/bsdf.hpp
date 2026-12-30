#pragma once
#include <metatron/render/material/interaction.hpp>
#include <metatron/core/infra/vector.hpp>

namespace mttr::render {

[[mttr::device]] auto lambert(f32 reflectance) noexcept -> f32;
[[mttr::device]] auto lambert(fv4 const& reflectance) noexcept -> fv4;

[[mttr::device]] auto fresnel(f32 cos_theta_i, f32 eta) noexcept -> f32;
[[mttr::device]] auto fresnel(f32 cos_theta_i, fv4 const& eta) noexcept -> fv4;
[[mttr::device]] auto fresnel(f32 cos_theta_i, f32 eta, f32 k) noexcept -> f32;
[[mttr::device]] auto fresnel(f32 cos_theta_i, fv4 const& eta, fv4 const& k) noexcept -> fv4;

[[mttr::device]] auto lambda(fv3 const& wo, f32 alpha_u, f32 alpha_v) noexcept -> f32;
[[mttr::device]] auto smith_mask(fv3 const& wo, f32 alpha_u, f32 alpha_v) noexcept -> f32;
[[mttr::device]] auto smith_shadow(fv3 const& wo, fv3 const& wi, f32 alpha_u, f32 alpha_v) noexcept -> f32;

[[mttr::device]] auto trowbridge_reitz(fv3 const& wm, f32 alpha_u, f32 alpha_v) noexcept -> f32;
[[mttr::device]] auto visible_trowbridge_reitz(fv3 const& wo, fv3 const& wm, f32 alpha_u, f32 alpha_v) noexcept -> f32;
[[mttr::device]] auto sample_vndf(fv3 const& wo, fv2 const& alpha, fv2 const& u) noexcept -> fv3;
[[mttr::device]] auto torrance_sparrow(
    bool reflective, f32 pr, f32 pt,
    fv4 const& F,
    fv3 const& wo, fv3 const& wi, fv3 const& wm,
    fv4 const& eta, fv2 const& alpha
) noexcept -> Bsdf_Interaction;

}
