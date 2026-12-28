#pragma once
#include <metatron/core/infra/buffer.hpp>
#include <metatron/core/math/bounding-box.hpp>
#include <string_view>

namespace mttr::render {

struct Nanovdb_Volume final {
    struct Descriptor final {
        std::string_view path{};
        std::string_view grid{};
        f32 scale = 1.f;
    };

    buf<u32, core::heap::coherent, 32> storage;
    core::Bounding_Box bbox;
    f32 scale;

    Nanovdb_Volume(Descriptor const& d) noexcept;

    [[mttr::device]] auto to_local(iv3 const& ijk) const noexcept -> fv3;
    [[mttr::device]] auto to_index(fv3 const& pos) const noexcept -> iv3;
    [[mttr::device]] auto dimensions() const noexcept -> uzv3;

    [[mttr::device]] auto inside(iv3 const& pos) const noexcept -> bool;
    [[mttr::device]] auto inside(fv3 const& pos) const noexcept -> bool;

    [[mttr::device]] auto bounding_box() const noexcept -> core::Bounding_Box;
    [[mttr::device]] auto bounding_box(fv3 const& pos) const noexcept -> core::Bounding_Box;
    [[mttr::device]] auto bounding_box(iv3 const& ijk) const noexcept -> core::Bounding_Box;

    [[mttr::device]] auto operator()(fv3 const& pos) const noexcept -> f32;
    [[mttr::device]] auto operator[](iv3 const& ijk) const noexcept -> f32;
};

}
