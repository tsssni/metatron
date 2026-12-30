#include <metatron/render/volume/uniform.hpp>

namespace mttr::render {

Uniform_Volume::Uniform_Volume(Descriptor const& d, core::recorder& recorder) noexcept
: bbox(d.bbox),
  dims(d.dimensions),
  voxel_size(core::prod(d.dimensions) > 0u ? (d.bbox.p_max - d.bbox.p_min) / d.dimensions : fv3{0.f}),
  scale(d.scale) {
    if (core::prod(d.dimensions) > 0u)
        storage.update(VK_FORMAT_R32_SFLOAT, d.dimensions, recorder);
}

auto Uniform_Volume::to_linear(iv3 const& ijk) const noexcept -> usize {
    return (usize(ijk[0]) * usize(dims[1]) + usize(ijk[1])) * usize(dims[2]) + usize(ijk[2]);
}
auto Uniform_Volume::to_coord(usize idx) const noexcept -> iv3 {
    auto d1 = usize(dims[1]);
    auto d2 = usize(dims[2]);
    return {i32(idx / (d1 * d2)), i32((idx / d2) % d1), i32(idx % d2)};
}

auto Uniform_Volume::to_local(iv3 const& ijk) const noexcept -> fv3 { return bbox.p_min + ijk * voxel_size; }
auto Uniform_Volume::to_index(fv3 const& pos) const noexcept -> iv3 { return core::floor((pos - bbox.p_min) / voxel_size); }
auto Uniform_Volume::dimensions() const noexcept -> uv3 { return dims; }

auto Uniform_Volume::inside(iv3 const& pos) const noexcept -> bool {
    return core::all([](i32 p, i32 q, auto) { return p >= 0 && p < q; }, pos, dims);
}
auto Uniform_Volume::inside(fv3 const& pos) const noexcept -> bool { return inside(to_index(pos)); }

auto Uniform_Volume::bounding_box() const noexcept -> core::Bounding_Box { return bbox; }
auto Uniform_Volume::bounding_box(fv3 const& pos) const noexcept -> core::Bounding_Box { return bounding_box(to_index(pos)); }
auto Uniform_Volume::bounding_box(iv3 const& ijk) const noexcept -> core::Bounding_Box {
    if (ijk == clamp(ijk, iv3{0}, dims - 1)) return {
        bbox.p_min + fv3(ijk + 0) * voxel_size,
        bbox.p_min + fv3(ijk + 1) * voxel_size,
    };
    else return bbox;
}

auto Uniform_Volume::operator()(fv3 const& pos) const noexcept -> f32 {
    return (*this)[to_index(pos)];
}
auto Uniform_Volume::operator[](iv3 const& ijk) const noexcept -> f32 {
    if (!inside(ijk)) return 0.f;
    return scale * storage[uv3{ijk}][0];
}

}
