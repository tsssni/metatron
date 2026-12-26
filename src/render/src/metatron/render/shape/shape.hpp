#pragma once
#include <metatron/render/shape/mesh.hpp>
#include <metatron/render/shape/sphere.hpp>
#include <metatron/core/infra/accel.hpp>
#include <metatron/core/infra/protocol.hpp>

namespace mtt::render {

struct Shape final : core::protocol<Mesh, Sphere> {
    using protocol::protocol;

    auto size() const noexcept -> usize;
    auto area(core::Transform const& t, usize idx) const noexcept -> f32;
    auto bounding_box(core::Transform const& t, usize idx) const noexcept -> core::Bounding_Box;
    auto normal_cone(core::Transform const& t, usize idx) const noexcept -> core::Cone;
    auto uv_bounds(usize idx) const noexcept -> std::tuple<fv2, fv4>;
    auto operator()(core::Ray const& r, fv3 const& np, fv2 const& bary, f32 t, usize idx) const noexcept -> Shape_Interaction;
    auto sample(core::Ray_Context const& ctx, fv2 const& u, usize idx) const noexcept -> Shape_Interaction;
    auto pdf(core::Ray const& r, fv3 const& np, usize idx) const noexcept -> f32;
    auto intersect() const noexcept -> core::intrfn;
};

auto inline Shape::size() const noexcept -> usize {
    return visit([&](auto* p) noexcept { return p->size(); });
}

auto inline Shape::area(core::Transform const& t, usize idx) const noexcept -> f32 {
    return visit([&, idx](auto* p) noexcept { return p->area(t, idx); });
}

auto inline Shape::bounding_box(core::Transform const& t, usize idx) const noexcept -> core::Bounding_Box {
    return visit([&, idx](auto* p) noexcept { return p->bounding_box(t, idx); });
}

auto inline Shape::normal_cone(core::Transform const& t, usize idx) const noexcept -> core::Cone {
    return visit([&, idx](auto* p) noexcept { return p->normal_cone(t, idx); });
}

auto inline Shape::uv_bounds(usize idx) const noexcept -> std::tuple<fv2, fv4> {
    return visit([idx](auto* p) noexcept { return p->uv_bounds(idx); });
}

auto inline Shape::operator()(core::Ray const& r, fv3 const& np, fv2 const& bary, f32 t, usize idx) const noexcept -> Shape_Interaction {
    return visit([&, t, idx](auto* p) noexcept { return (*p)(r, np, bary, t, idx); });
}

auto inline Shape::sample(core::Ray_Context const& ctx, fv2 const& u, usize idx) const noexcept -> Shape_Interaction {
    return visit([&, idx](auto* p) noexcept { return p->sample(ctx, u, idx); });
}

auto inline Shape::pdf(core::Ray const& r, fv3 const& np, usize idx) const noexcept -> f32 {
    return visit([&, idx](auto* p) noexcept { return p->pdf(r, np, idx); });
}

auto inline Shape::intersect() const noexcept -> core::intrfn {
    return visit([](auto* p) noexcept { return p->intersect(); });
}

template<typename T>
concept Intersectable = Shape::ts::template contains<T>;

auto solid_angle_jacobian(core::Transform const& t, fv3 const& wl) noexcept -> f32;

}
