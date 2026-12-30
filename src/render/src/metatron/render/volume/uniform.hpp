#pragma once
#include <metatron/core/infra/command.hpp>
#include <metatron/core/infra/image.hpp>
#include <metatron/core/math/bounding-box.hpp>

namespace mttr::render {

struct Uniform_Volume final {
    struct Descriptor final {
        core::Bounding_Box bbox{};
        uv3 dimensions{};
        f32 scale = 1.f;
    };

    core::Bounding_Box bbox;
    iv3 dims;
    fv3 voxel_size;
    f32 scale;
    ft3 storage;

    Uniform_Volume(Descriptor const& d, core::recorder& recorder) noexcept;

    [[mttr::device]] auto to_linear(iv3 const& ijk) const noexcept -> usize;
    [[mttr::device]] auto to_coord(usize idx) const noexcept -> iv3;
    [[mttr::device]] auto to_local(iv3 const& ijk) const noexcept -> fv3;
    [[mttr::device]] auto to_index(fv3 const& pos) const noexcept -> iv3;
    [[mttr::device]] auto dimensions() const noexcept -> uv3;

    [[mttr::device]] auto inside(iv3 const& pos) const noexcept -> bool;
    [[mttr::device]] auto inside(fv3 const& pos) const noexcept -> bool;

    [[mttr::device]] auto bounding_box() const noexcept -> core::Bounding_Box;
    [[mttr::device]] auto bounding_box(fv3 const& pos) const noexcept -> core::Bounding_Box;
    [[mttr::device]] auto bounding_box(iv3 const& ijk) const noexcept -> core::Bounding_Box;

    [[mttr::device]] auto operator()(fv3 const& pos) const noexcept -> f32;
    [[mttr::device]] auto operator[](iv3 const& ijk) const noexcept -> f32;
};

}
