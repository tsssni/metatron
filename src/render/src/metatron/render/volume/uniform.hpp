#pragma once
#include <metatron/core/infra/prelude.hpp>
#include <metatron/core/math/bounding-box.hpp>

namespace mtt::render {

struct Uniform_Volume final {
    struct Descriptor final {
        core::Bounding_Box bbox{};
        uzv3 dimensions{};
        f32 scale = 1.f;
    };

    core::Bounding_Box bbox;
    iv3 dims;
    fv3 voxel_size;
    f32 scale;
    ft3 storage;

    Uniform_Volume(Descriptor const& d) noexcept;

    auto to_linear(iv3 const& ijk) const noexcept -> usize;
    auto to_coord(usize idx) const noexcept -> iv3;
    auto to_local(iv3 const& ijk) const noexcept -> fv3;
    auto to_index(fv3 const& pos) const noexcept -> iv3;
    auto dimensions() const noexcept -> uzv3;

    auto inside(iv3 const& pos) const noexcept -> bool;
    auto inside(fv3 const& pos) const noexcept -> bool;

    auto bounding_box() const noexcept -> core::Bounding_Box;
    auto bounding_box(fv3 const& pos) const noexcept -> core::Bounding_Box;
    auto bounding_box(iv3 const& ijk) const noexcept -> core::Bounding_Box;

    auto operator()(fv3 const& pos) const noexcept -> f32;
    auto operator[](iv3 const& ijk) const noexcept -> f32;
};

}
