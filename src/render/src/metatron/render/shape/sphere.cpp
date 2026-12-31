#include <metatron/core/distribution/sphere.hpp>
#include <metatron/render/shape/sphere.hpp>
#include <metatron/render/texture/image.hpp>
#include <metatron/core/distribution/cone.hpp>
#include <metatron/core/infra/cmath.hpp>
#include <metatron/core/infra/quaternion.hpp>

namespace mttr::render {

namespace {

[[mttr::intersection]] auto intersect(core::Ray const& r, u32 idx, void const* data) noexcept -> core::blas::hit {
    return ((Sphere const*)data)->hit(r);
}

}

Sphere::Sphere(Descriptor const& d, core::recorder& recorder) noexcept {
    if (!d.opacity.empty()) opacity = Image_Vector_Texture{{d.opacity}, recorder}.texture;
}

auto Sphere::size() const noexcept -> usize {
    return 1uz;
}

auto Sphere::area(core::Transform const& t, usize idx) const noexcept -> f32 {
    auto sx = core::length(fv3{fv4{1.f, 0.f, 0.f, 0.f} | t});
    auto sy = core::length(fv3{fv4{0.f, 1.f, 0.f, 0.f} | t});
    auto sz = core::length(fv3{fv4{0.f, 0.f, 1.f, 0.f} | t});
    return 4.f * core::pi * (sx * sy + sy * sz + sz * sx) / 3.f;
}

auto Sphere::bounding_box(core::Transform const& t, usize idx) const noexcept -> core::Bounding_Box {
    auto bbox = core::Bounding_Box{{-1.f}, {1.f}};
    return bbox | t;
}

auto Sphere::normal_cone(core::Transform const& t, usize idx) const noexcept -> core::Cone {
    return {{0.f, 1.f, 0.f}, -1.f};
}

auto Sphere::uv_bounds(usize idx) const noexcept -> std::tuple<fv2, fv4> {
    return {{0.5f, 0.5f}, {1.f, 0.f, 0.f, 1.f}};
}

auto Sphere::operator()(core::Ray const& r, f32 t, usize idx) const noexcept -> std::tuple<fv3, fv3> {
    auto p = r.o + t * r.d;
    return {p, p};
}

auto Sphere::operator()(core::Ray const& r, fv2 const& bary, f32 t, usize idx) const noexcept -> Shape_Interaction {
    auto p = r.o + t * r.d;
    auto n = p;
    auto [theta, phi] = core::cartesian_to_unit_spherical(p);
    auto uv = fv2{theta / core::pi, phi / (2.f * core::pi)};

    auto dpdu = fv3{
        core::cos(theta) * core::cos(phi),
        -core::sin(theta),
        core::cos(theta) * core::sin(phi),
    };
    auto dpdv = fv3{
        -core::sin(theta) * core::sin(phi),
        0.f,
        core::sin(theta) * core::cos(phi),
    };
    dpdu *= core::pi;
    dpdv *= 2.f * core::pi;

    auto dndu = dpdu;
    auto dndv = dpdv;
    auto tn = core::gram_schmidt(core::normalize(dpdu), n);
    auto bn = core::cross(tn, n);
    return {p, n, n, tn, bn, uv, dpdu, dpdv, dndu, dndv};
}

auto Sphere::pdf(core::Ray const& r, fv3 const& np, usize idx) const noexcept -> f32 {
    auto d2 = core::dot(r.o, r.o);
    return d2 <= 1.f ? 0.f : core::Cone_Distribution{core::pow<1, 2>(1.f - 1.f / d2)}.pdf();
}

auto Sphere::sample(core::Ray_Context const& ctx, fv2 const& u, usize idx) const noexcept -> std::tuple<fv3, fv2, f32> {
    auto d2 = core::dot(ctx.r.o, ctx.r.o);
    if (d2 <= 1.f) return {};
    auto cos_theta_max = core::pow<1, 2>(1.f - 1.f / d2);
    auto distr = core::Cone_Distribution{cos_theta_max};
    auto dir = core::normalize(-ctx.r.o);
    auto sdir = distr.sample(u);
    auto rot = fq::from_rotation_between({0.f, 1.f, 0.f}, dir);
    sdir = core::rotate(sdir, rot);
    auto r = core::Ray{ctx.r.o, sdir};
    auto h = hit(r);
    if (!h) return {};
    auto p = r.o + h.t * r.d;
    auto [theta, phi] = core::cartesian_to_unit_spherical(p);
    return {p, {theta / core::pi, phi / (2.f * core::pi)}, distr.pdf()};
}

auto Sphere::hit(core::Ray const& r) const noexcept -> core::blas::hit {
    auto a = core::dot(r.d, r.d);
    auto b = core::dot(r.o, r.d) * 2.f;
    auto c = core::dot(r.o, r.o) - 1.f;

    auto delta = b * b - 4.f * a * c;
    if (delta < 0.f) return {};

    auto x0 = (-b - core::pow<1, 2>(delta)) / (2.f * a);
    auto x1 = (-b + core::pow<1, 2>(delta)) / (2.f * a);
    if (x1 < 0.f) return {};

    auto test = [&](f32 t) noexcept -> bool {
        if (!opacity) return true;
        auto [theta, phi] = core::cartesian_to_unit_spherical(r.o + t * r.d);
        auto uv = fv2{theta / core::pi, phi / (2.f * core::pi)};
        return opacity[fv3{uv, 0.f}][0] >= 0.5f;
    };
    if (x0 >= 0.f && test(x0)) return {{}, x0, true};
    if (test(x1)) return {{}, x1, false};
    return {};
}

auto Sphere::intersect() const noexcept -> uptr {
    return core::intersect<render::intersect>();
}

}
