#pragma once
#include <metatron/core/math/cmath.hpp>

namespace mtt::core {

auto inline constexpr cartesian_to_unit_spherical(fv3 const& d) noexcept -> fv2 {
    auto theta = acos(clamp(d[1], -1.f, 1.f));
    auto phi = atan2(d[2], d[0]);
    if (phi < 0.f) phi += 2.f * pi;
    return {theta, phi};
}

auto inline constexpr unit_spherical_to_cartesian(f32 cos_theta, f32 phi) noexcept -> fv3 {
    auto sin_theta_2 = 1.f - cos_theta * cos_theta;
    auto sin_theta = pow<1, 2, true>(sin_theta_2);
    auto x = sin_theta * cos(phi);
    auto z = sin_theta * sin(phi);
    auto y = cos_theta;
    return {x, y, z};
}

auto inline constexpr unit_spherical_to_cartesian(fv2 const& s) noexcept -> fv3 {
    auto [theta, phi] = s;
    return unit_spherical_to_cartesian(cos(theta), phi);
}

auto inline constexpr cartesian_to_spherical(fv3 const& d) noexcept -> fv3 {
    auto r = length(d);
    auto nd = normalize(d);
    auto [theta, phi] = cartesian_to_unit_spherical(nd);
    return {r, theta, phi};
}

auto inline constexpr spherical_to_cartesian(f32 r, f32 cos_theta, f32 phi) noexcept -> fv3 {
    auto c = unit_spherical_to_cartesian(cos_theta, phi);
    return r * c;
}

auto inline constexpr spherical_to_cartesian(fv3 const& s) noexcept -> fv3 {
    auto r = s[0];
    auto theta = s[1];
    auto phi = s[2];
    return spherical_to_cartesian(r, cos(theta), phi);
}

auto inline constexpr unit_to_cos_theta(fv3 const& d) noexcept -> f32 {
    return d[1];
}

auto inline constexpr unit_to_cos2_theta(fv3 const& d) noexcept -> f32 {
    return d[1] * d[1];
}

auto inline constexpr unit_to_sin2_theta(fv3 const& d) noexcept -> f32 {
    return max(0.f, 1.f - d[1] * d[1]);
}

auto inline constexpr unit_to_sin_theta(fv3 const& d) noexcept -> f32 {
    return pow<1, 2>(unit_to_sin2_theta(d));
}

auto inline constexpr unit_to_tan2_theta(fv3 const& d) noexcept -> f32 {
    return unit_to_sin2_theta(d) / unit_to_cos2_theta(d);
}

auto inline constexpr unit_to_tan_theta(fv3 const& d) noexcept -> f32 {
    return unit_to_sin_theta(d) / unit_to_cos_theta(d);
}

auto inline constexpr unit_to_cos_phi(fv3 const& d) noexcept -> f32 {
    auto sin_theta = unit_to_sin_theta(d);
    return clamp(guarded_div(d[0], sin_theta), -1.f, 1.f);
}

auto inline constexpr unit_to_sin_phi(fv3 const& d) noexcept -> f32 {
    auto sin_theta = unit_to_sin_theta(d);
    return clamp(guarded_div(d[2], sin_theta), -1.f, 1.f);
}

}
