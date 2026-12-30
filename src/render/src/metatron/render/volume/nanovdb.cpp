#include <metatron/render/volume/nanovdb.hpp>
#include <metatron/core/infra/cmath.hpp>
#include <metatron/core/stl/filesystem.hpp>
#include <metatron/core/stl/print.hpp>
#include <nanovdb/io/IO.h>

#define PNANOVDB_C
#define PNANOVDB_BUF_CUSTOM
#define PNANOVDB_MEMCPY_CUSTOM
#define pnanovdb_memcpy __builtin_memcpy

struct pnanovdb_buf_t {
    mttr::u32 const* data;
};

auto inline pnanovdb_buf_read_uint32(pnanovdb_buf_t buf, mttr::u64 byte_offset) noexcept -> mttr::u32 {
    return buf.data[byte_offset >> 2u];
}

auto inline pnanovdb_buf_read_uint64(pnanovdb_buf_t buf, mttr::u64 byte_offset) noexcept -> mttr::u64 {
    auto word = byte_offset >> 2u;
    return mttr::u64(buf.data[word]) | (mttr::u64(buf.data[word + 1u]) << 32u);
}

auto inline pnanovdb_buf_write_uint32(pnanovdb_buf_t, mttr::u64, mttr::u32) noexcept -> void {}
auto inline pnanovdb_buf_write_uint64(pnanovdb_buf_t, mttr::u64, mttr::u64) noexcept -> void {}

using pnanovdb_grid_type_t = mttr::u32;
#define PNANOVDB_GRID_TYPE_GET(grid_typeIn, nameIn) pnanovdb_grid_type_constants[grid_typeIn].nameIn

#include <nanovdb/PNanoVDB.h>

namespace mttr::render {

namespace {

auto make_buf(buf<u32> const& storage) noexcept -> pnanovdb_buf_t {
    return {storage.ptr};
}

auto to_pnanovdb(fv3 const& x) noexcept -> pnanovdb_vec3_t {
    return {x[0], x[1], -x[2]};
}

auto to_pnanovdb(iv3 const& x) noexcept -> pnanovdb_coord_t {
    return {x[0], x[1], -x[2]};
}

auto from_pnanovdb(pnanovdb_vec3_t const& x) noexcept -> fv3 {
    return {x.x, x.y, -x.z};
}

auto from_pnanovdb(pnanovdb_coord_t const& x) noexcept -> iv3 {
    return {x.x, x.y, -x.z};
}

auto make_root(pnanovdb_buf_t buf) noexcept -> pnanovdb_root_handle_t {
    auto grid = pnanovdb_grid_handle_t{pnanovdb_address_null()};
    auto tree = pnanovdb_grid_get_tree(buf, grid);
    return pnanovdb_tree_get_root(buf, tree);
}

auto index_bbox(pnanovdb_buf_t buf) noexcept -> core::Bounding_Box {
    auto root = make_root(buf);
    auto p_min = from_pnanovdb(pnanovdb_root_get_bbox_min(buf, root));
    auto p_max = from_pnanovdb(pnanovdb_root_get_bbox_max(buf, root));
    auto z = p_min[2];
    p_min[2] = p_max[2];
    p_max[2] = z;
    return {fv3{p_min}, fv3{p_max}};
}

}

Nanovdb_Volume::Nanovdb_Volume(Descriptor const& d) noexcept
: scale(d.scale) {
    auto path = core::filesystem::find(d.path);
    auto handle = d.grid.empty() ? nanovdb::io::readGrid(path) : nanovdb::io::readGrid(path, std::string{d.grid});
    auto* g = handle.grid<f32>();
    if (!g) core::abort("nanovdb: {} has no float grid", d.path);

    auto wb = g->worldBBox();
    auto p_min = fv3{f32(wb.min()[0]), f32(wb.min()[1]), -f32(wb.max()[2])};
    auto p_max = fv3{f32(wb.max()[0]), f32(wb.max()[1]), -f32(wb.min()[2])};
    bbox = {p_min, p_max};
    storage = buf<u32>{
        std::span<u32 const>{(u32 const*)g, (usize(g->gridSize()) + 3uz) / sizeof(u32)},
        std::align_val_t{32uz},
    };
}

auto Nanovdb_Volume::to_local(iv3 const& ijk) const noexcept -> fv3 {
    auto buf = make_buf(storage);
    auto grid = pnanovdb_grid_handle_t{pnanovdb_address_null()};
    auto v = to_pnanovdb(fv3{ijk});
    return from_pnanovdb(pnanovdb_grid_index_to_worldf(buf, grid, &v));
}

auto Nanovdb_Volume::to_index(fv3 const& pos) const noexcept -> iv3 {
    auto buf = make_buf(storage);
    auto grid = pnanovdb_grid_handle_t{pnanovdb_address_null()};
    auto v = to_pnanovdb(pos);
    return core::floor(from_pnanovdb(pnanovdb_grid_world_to_indexf(buf, grid, &v)));
}

auto Nanovdb_Volume::dimensions() const noexcept -> uv3 {
    auto b = index_bbox(make_buf(storage));
    return (b.p_max - b.p_min) + 1;
}

auto Nanovdb_Volume::inside(iv3 const& pos) const noexcept -> bool {
    auto b = index_bbox(make_buf(storage));
    auto fpos = fv3{pos};
    return fpos >= b.p_min && fpos <= b.p_max;
}

auto Nanovdb_Volume::inside(fv3 const& pos) const noexcept -> bool {
    return inside(to_index(pos));
}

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
    auto buf = make_buf(storage);
    auto grid = pnanovdb_grid_handle_t{pnanovdb_address_null()};
    auto v = to_pnanovdb(pos);
    auto p = pnanovdb_grid_world_to_indexf(buf, grid, &v);
    auto idx = fv3{p.x, p.y, p.z};
    auto ijk = core::floor(idx);
    auto w = idx - ijk;
    auto base = iv3{ijk};

    auto acc = pnanovdb_readaccessor_t{};
    pnanovdb_readaccessor_init(&acc, make_root(buf));
    auto fetch = [&](i32 dx, i32 dy, i32 dz) noexcept -> f32 {
        auto c = pnanovdb_coord_t{base[0] + dx, base[1] + dy, base[2] + dz};
        auto addr = pnanovdb_readaccessor_get_value_address(PNANOVDB_GRID_TYPE_FLOAT, buf, &acc, &c);
        return pnanovdb_read_float(buf, addr);
    };

    auto c00 = core::lerp(fetch(0, 0, 0), fetch(0, 0, 1), w[2]);
    auto c01 = core::lerp(fetch(0, 1, 0), fetch(0, 1, 1), w[2]);
    auto c10 = core::lerp(fetch(1, 0, 0), fetch(1, 0, 1), w[2]);
    auto c11 = core::lerp(fetch(1, 1, 0), fetch(1, 1, 1), w[2]);
    auto c0 = core::lerp(c00, c01, w[1]);
    auto c1 = core::lerp(c10, c11, w[1]);
    return scale * core::lerp(c0, c1, w[0]);
}

auto Nanovdb_Volume::operator[](iv3 const& ijk) const noexcept -> f32 {
    auto buf = make_buf(storage);
    auto acc = pnanovdb_readaccessor_t{};
    pnanovdb_readaccessor_init(&acc, make_root(buf));
    auto c = to_pnanovdb(ijk);
    auto addr = pnanovdb_readaccessor_get_value_address(PNANOVDB_GRID_TYPE_FLOAT, buf, &acc, &c);
    return scale * pnanovdb_read_float(buf, addr);
}

}
