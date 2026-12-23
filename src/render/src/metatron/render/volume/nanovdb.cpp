#include <metatron/render/volume/nanovdb.hpp>
#include <metatron/core/stl/concept.hpp>
#include <metatron/core/stl/filesystem.hpp>
#include <metatron/core/stl/print.hpp>
#include <nanovdb/math/SampleFromVoxels.h>

namespace mtt::render {

template<typename T, usize n>
auto to_nanovdb(core::vector<T, n> x) {
    if constexpr (n == 3) {
        if constexpr (core::floating_point<T>)
            return nanovdb::math::Vec3<T>{x[0], x[1], -x[2]};
        else if constexpr (std::integral<T>)
            return nanovdb::math::Coord{x[0], x[1], -x[2]};
    }
}

template<typename T>
auto from_nanovdb(nanovdb::math::Vec3<T> const& x) -> core::vector<T, 3> { return {x[0], x[1], -x[2]}; }
auto from_nanovdb(nanovdb::math::Coord const& x) -> iv3 { return {x.x(), x.y(), -x.z()}; }

auto from_nanovdb(nanovdb::Vec3dBBox const& bbox) {
    auto p_min = from_nanovdb(nanovdb::math::Vec3f{bbox.min()});
    auto p_max = from_nanovdb(nanovdb::math::Vec3f{bbox.max()});
    std::swap(p_min[2], p_max[2]);
    return core::Bounding_Box{p_min, p_max};
}

auto from_nanovdb(nanovdb::CoordBBox const& bbox) {
    auto p_min = from_nanovdb(bbox.min());
    auto p_max = from_nanovdb(bbox.max());
    std::swap(p_min[2], p_max[2]);
    return core::Bounding_Box{p_min, p_max};
}

Nanovdb_Volume::Nanovdb_Volume(Descriptor const& d, core::recorder& recorder) noexcept
: scale(d.scale) {
    auto path = core::filesystem::find(d.path);
    handle = d.grid == "" ? nanovdb::io::readGrid(path) : nanovdb::io::readGrid(path, std::string{d.grid});
    bbox = from_nanovdb(grid()->worldBBox());
}

auto Nanovdb_Volume::to_local(iv3 const& ijk) const noexcept -> fv3 {
    return from_nanovdb(grid()->indexToWorldF(to_nanovdb(fv3{ijk})));
}
auto Nanovdb_Volume::to_index(fv3 const& pos) const noexcept -> iv3 {
    return from_nanovdb(grid()->worldToIndexF(to_nanovdb(pos)).floor());
}
auto Nanovdb_Volume::dimensions() const noexcept -> uzv3 {
    auto bbox = from_nanovdb(grid()->indexBBox());
    return (bbox.p_max - bbox.p_min) + 1;
}

auto Nanovdb_Volume::inside(iv3 const& pos) const noexcept -> bool {
    auto bbox = from_nanovdb(grid()->indexBBox());
    auto fpos = fv3{pos};
    return fpos >= bbox.p_min && fpos <= bbox.p_max;
}
auto Nanovdb_Volume::inside(fv3 const& pos) const noexcept -> bool { return inside(to_index(pos)); }

auto Nanovdb_Volume::bounding_box() const noexcept -> core::Bounding_Box {
    return bbox;
}
auto Nanovdb_Volume::bounding_box(fv3 const& pos) const noexcept -> core::Bounding_Box {
    return bounding_box(to_index(pos));
}
auto Nanovdb_Volume::bounding_box(iv3 const& ijk) const noexcept -> core::Bounding_Box {
    if (inside(ijk)) return {to_local(ijk), to_local(ijk + 1)};
    else return bounding_box();
}

auto Nanovdb_Volume::operator()(fv3 const& pos) const noexcept -> f32 {
    using Sampler = nanovdb::math::SampleFromVoxels<nanovdb::NanoTree<f32>, 1, false>;
    return scale * Sampler(grid()->tree())(grid()->worldToIndexF(to_nanovdb(pos)));
}

auto Nanovdb_Volume::operator[](iv3 const& ijk) noexcept -> f32& {
    core::abort("nanovdb is readonly");
    return *(f32*)handle.data();
}

auto Nanovdb_Volume::operator[](iv3 const& ijk) const noexcept -> f32 {
    return scale * grid()->tree().getValue(to_nanovdb(ijk));
}

auto Nanovdb_Volume::grid() const -> nanovdb::FloatGrid const* { return handle.grid<f32>(); }

}
