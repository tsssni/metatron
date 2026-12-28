#pragma once
#include <metatron/core/math/ray.hpp>

namespace mttr::core {

struct Plane final {
    f32 a, b, c, d;
    constexpr Plane(f32 a, f32 b, f32 c, f32 d) noexcept;
    constexpr Plane(fv3 const& p, fv3 const& n) noexcept;
};

constexpr Plane::Plane(f32 a, f32 b, f32 c, f32 d) noexcept
: a(a), b(b), c(c), d(d) {}
constexpr Plane::Plane(fv3 const& p, fv3 const& n) noexcept
: a(n[0]), b(n[1]), c(n[2]), d(-dot(n, p)) {}

auto constexpr hit(Ray const& r, Plane const& p) noexcept -> f32 {
    auto n = fv3{p.a, p.b, p.c};
    auto no = dot(n, r.o) + p.d;
    auto nd = dot(n, r.d);
    return abs(nd) < epsilon<f32> ? high<f32> : -no / nd;
}

}
