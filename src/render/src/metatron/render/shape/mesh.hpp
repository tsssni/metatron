#pragma once
#include <metatron/render/shape/interaction.hpp>
#include <metatron/core/infra/accel.hpp>
#include <metatron/core/infra/image.hpp>
#include <string_view>

namespace mttr::render {

struct Mesh final {
    struct Descriptor final {
        std::string_view path{};
        std::string_view micromap{};
        std::string_view opacity{};
    };

    core::span<buf<uv3>> indices;
    core::span<buf<fv3>> vertices;

    buf<fv3> normals;
    buf<fv2> uvs;

    buf<fv3> dpdu;
    buf<fv3> dpdv;
    buf<fv3> dndu;
    buf<fv3> dndv;

    ft2 opacity{};
    core::omm::map micromap{};

    Mesh(Descriptor const& d, core::recorder& recorder) noexcept;

    [[mttr::device]] auto size() const noexcept -> usize;
    [[mttr::device]] auto area(core::Transform const& t, usize idx) const noexcept -> f32;
    [[mttr::device]] auto bounding_box(core::Transform const& t, usize idx) const noexcept -> core::Bounding_Box;
    [[mttr::device]] auto normal_cone(core::Transform const& t, usize idx) const noexcept -> core::Cone;
    [[mttr::device]] auto uv_bounds(usize idx) const noexcept -> std::tuple<fv2, fv4>;

    [[mttr::device]] auto operator()(core::Ray const& r, f32 t, usize idx) const noexcept -> std::tuple<fv3, fv3>;
    [[mttr::device]] auto operator()(core::Ray const& r, fv2 const& bary, f32 t, usize idx) const noexcept -> Shape_Interaction;
    // sphere triangle sampling: https://pbr-book.org/4ed/Shapes/Triangle_Meshes
    [[mttr::device]] auto sample(core::Ray_Context const& ctx, fv2 const& u, usize idx) const noexcept -> std::tuple<fv3, fv2, f32>;
    [[mttr::device]] auto pdf(core::Ray const& r, fv3 const& np, usize idx) const noexcept -> f32;
    auto intersect() const noexcept -> uptr;

private:
    template<typename T>
    auto blerp(T const* vs, fv3 const& b, usize idx) const noexcept -> T;
};

template<typename T>
auto Mesh::blerp(T const* vs, fv3 const& b, usize idx) const noexcept -> T {
    if (!vs) return {};
    auto prim = indices[idx];
    return core::blerp<T>({vs[prim[0]], vs[prim[1]], vs[prim[2]]}, b);
}

}
