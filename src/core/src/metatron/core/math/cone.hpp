#pragma once
#include <metatron/core/infra/vector.hpp>
#include <metatron/core/math/cmath.hpp>
#include <metatron/core/math/constant.hpp>

namespace mtt::core {

struct Cone final {
    fv3 w = {0.f};
    f32 cos_theta = inf<f32>;
};

auto constexpr merge(Cone const& a, Cone const& b) noexcept -> Cone {
    if (a.cos_theta == inf<f32>) return b;
    if (b.cos_theta == inf<f32>) return a;

    auto theta_a = acos(a.cos_theta);
    auto theta_b = acos(b.cos_theta);
    auto theta_d = angle(a.w, b.w);
    if (min(theta_d + theta_b, pi) <= theta_a) return a;
    if (min(theta_d + theta_a, pi) <= theta_b) return b;

    auto theta_o = (theta_a + theta_d + theta_b) * 0.5f;
    if (theta_o >= pi) return {{0.f, 1.f, 0.f}, -1.f};
    auto theta_r = theta_o - theta_a;
    auto wr = cross(a.w, b.w);
    if (dot(wr, wr) < epsilon<f32>) return {{0.f, 1.f, 0.f}, -1.f};

    auto k = normalize(wr);
    auto w = normalize(cos(theta_r) * a.w + sin(theta_r) * cross(k, a.w));
    return {w, cos(theta_o)};
}

auto constexpr dotmax(Cone const& c, fv3 const& v) noexcept -> f32 {
    if (c.cos_theta == inf<f32>) return -1.f;
    auto cos_t = clamp(dot(c.w, v), -1.f, 1.f);
    if (cos_t >= c.cos_theta) return 1.f;

    auto sin_t = pow<1, 2, true>(1.f - cos_t * cos_t);
    auto sin_c = pow<1, 2, true>(1.f - c.cos_theta * c.cos_theta);
    return cos_t * c.cos_theta + sin_t * sin_c;
}

auto constexpr dotmax(Cone const& a, Cone const& b) noexcept -> f32 {
    if (a.cos_theta == inf<f32> || b.cos_theta == inf<f32>) return -1.f;
    auto cos_t = clamp(dot(a.w, b.w), -1.f, 1.f);
    if (cos_t >= a.cos_theta) return 1.f;

    auto sin_t = pow<1, 2, true>(1.f - cos_t * cos_t);
    auto sin_a = pow<1, 2, true>(1.f - a.cos_theta * a.cos_theta);
    auto cos_1 = cos_t * a.cos_theta + sin_t * sin_a;
    if (cos_1 >= b.cos_theta) return 1.f;

    auto sin_1 = max(0.f, sin_t * a.cos_theta - cos_t * sin_a);
    auto sin_b = pow<1, 2, true>(1.f - b.cos_theta * b.cos_theta);
    return cos_1 * b.cos_theta + sin_1 * sin_b;
}

}
