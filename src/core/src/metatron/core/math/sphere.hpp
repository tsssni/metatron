#pragma once
#include <metatron/core/infra/cmath.hpp>

namespace mttr::core {

auto constexpr cartesian_to_unit_spherical(fv3 const& d) noexcept -> fv2 {
    auto theta = acos(clamp(d[1], -1.f, 1.f));
    auto phi = atan2(d[2], d[0]);
    if (phi < 0.f) phi += 2.f * pi;
    return {theta, phi};
}

auto constexpr unit_spherical_to_cartesian(f32 cos_theta, f32 phi) noexcept -> fv3 {
    auto sin_theta_2 = 1.f - cos_theta * cos_theta;
    auto sin_theta = pow<1, 2, true>(sin_theta_2);
    auto x = sin_theta * cos(phi);
    auto z = sin_theta * sin(phi);
    auto y = cos_theta;
    return {x, y, z};
}

auto constexpr unit_spherical_to_cartesian(fv2 const& s) noexcept -> fv3 {
    auto [theta, phi] = s;
    return unit_spherical_to_cartesian(cos(theta), phi);
}

auto constexpr cartesian_to_spherical(fv3 const& d) noexcept -> fv3 {
    auto r = length(d);
    auto nd = normalize(d);
    auto [theta, phi] = cartesian_to_unit_spherical(nd);
    return {r, theta, phi};
}

auto constexpr spherical_to_cartesian(f32 r, f32 cos_theta, f32 phi) noexcept -> fv3 {
    auto c = unit_spherical_to_cartesian(cos_theta, phi);
    return r * c;
}

auto constexpr spherical_to_cartesian(fv3 const& s) noexcept -> fv3 {
    auto r = s[0];
    auto theta = s[1];
    auto phi = s[2];
    return spherical_to_cartesian(r, cos(theta), phi);
}

auto constexpr equal_area_to_cartesian(fv2 const& p) noexcept -> fv3 {
    auto u = 2.f * p[0] - 1.f;
    auto v = 2.f * p[1] - 1.f;
    auto up = abs(u);
    auto vp = abs(v);
    auto sd = 1.f - (up + vp);
    auto r = 1.f - abs(sd);
    auto phi = (r == 0.f ? 1.f : (vp - up) / r + 1.f) * (pi * 0.25f);
    auto y = sd < 0.f ? -(1.f - r * r) : 1.f - r * r;
    auto sin_theta = r * pow<1, 2, true>(2.f - r * r);
    auto x = (u < 0.f ? -cos(phi) : cos(phi)) * sin_theta;
    auto z = (v < 0.f ? -sin(phi) : sin(phi)) * sin_theta;
    return {x, y, z};
}

auto constexpr cartesian_to_equal_area(fv3 const& d) noexcept -> fv2 {
    auto ax = abs(d[0]);
    auto ay = abs(d[1]);
    auto az = abs(d[2]);
    auto r = pow<1, 2, true>(1.f - ay);
    auto a = max(ax, az);
    auto b = min(ax, az);
    auto phi = a == 0.f ? 0.f : atan2(b, a) * (2.f / pi);
    if (ax < az) phi = 1.f - phi;
    auto v = phi * r;
    auto u = r - v;
    if (d[1] < 0.f) {
        auto tmp = u;
        u = 1.f - v;
        v = 1.f - tmp;
    }
    if (d[0] < 0.f) u = -u;
    if (d[2] < 0.f) v = -v;
    return {0.5f * (u + 1.f), 0.5f * (v + 1.f)};
}

auto constexpr unit_to_cos_theta(fv3 const& d) noexcept -> f32 {
    return d[1];
}

auto constexpr unit_to_cos2_theta(fv3 const& d) noexcept -> f32 {
    return d[1] * d[1];
}

auto constexpr unit_to_sin2_theta(fv3 const& d) noexcept -> f32 {
    return max(0.f, 1.f - d[1] * d[1]);
}

auto constexpr unit_to_sin_theta(fv3 const& d) noexcept -> f32 {
    return pow<1, 2>(unit_to_sin2_theta(d));
}

auto constexpr unit_to_tan2_theta(fv3 const& d) noexcept -> f32 {
    return unit_to_sin2_theta(d) / unit_to_cos2_theta(d);
}

auto constexpr unit_to_tan_theta(fv3 const& d) noexcept -> f32 {
    return unit_to_sin_theta(d) / unit_to_cos_theta(d);
}

auto constexpr unit_to_cos_phi(fv3 const& d) noexcept -> f32 {
    auto sin_theta = unit_to_sin_theta(d);
    return clamp(guarded_div(d[0], sin_theta), -1.f, 1.f);
}

auto constexpr unit_to_sin_phi(fv3 const& d) noexcept -> f32 {
    auto sin_theta = unit_to_sin_theta(d);
    return clamp(guarded_div(d[2], sin_theta), -1.f, 1.f);
}

}
