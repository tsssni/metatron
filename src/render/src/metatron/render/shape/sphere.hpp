#pragma once
#include <metatron/render/shape/interaction.hpp>
#include <metatron/core/infra/accel.hpp>
#include <metatron/core/infra/image.hpp>
#include <string_view>

namespace mttr::render {

struct Sphere final {
    struct Descriptor final {
        std::string_view opacity{};
    };

    ft2 opacity{};

    Sphere() noexcept = default;
    Sphere(Descriptor const& d, core::recorder& recorder) noexcept;

    [[mttr::device]] auto size() const noexcept -> usize;
    [[mttr::device]] auto area(core::Transform const& t, usize idx = 0uz) const noexcept -> f32;
    [[mttr::device]] auto bounding_box(core::Transform const& t, usize idx) const noexcept -> core::Bounding_Box;
    [[mttr::device]] auto normal_cone(core::Transform const& t, usize idx = 0uz) const noexcept -> core::Cone;
    [[mttr::device]] auto uv_bounds(usize idx = 0uz) const noexcept -> std::tuple<fv2, fv4>;

    [[mttr::device]] auto operator()(core::Ray const& r, f32 t, usize idx = 0uz) const noexcept -> std::tuple<fv3, fv3>;
    [[mttr::device]] auto operator()(core::Ray const& r, fv2 const& bary, f32 t, usize idx = 0uz) const noexcept -> Shape_Interaction;
    [[mttr::device]] auto sample(core::Ray_Context const& ctx, fv2 const& u, usize idx = 0uz) const noexcept -> std::tuple<fv3, fv2, f32>;
    [[mttr::device]] auto pdf(core::Ray const& r, fv3 const& np, usize idx = 0uz) const noexcept -> f32;
    [[mttr::device]] auto hit(core::Ray const& r) const noexcept -> core::blas::hit;
    auto intersect() const noexcept -> uptr;
};

}
