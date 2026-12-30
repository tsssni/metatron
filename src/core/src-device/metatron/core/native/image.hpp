#pragma once
#include <metatron/core/native/builtin.hpp>

namespace mttr::core {

namespace device::image {

namespace sampled {

[[mttr::builtin, gnu::const]] auto size(u32 idx, u32 dims, u32 mip) noexcept -> vec<u32, 3>;
[[mttr::builtin, gnu::pure]] auto grad(u32 idx, vec<f32, 2> uv, vec<f32, 2> dpdx, vec<f32, 2> dpdy) noexcept -> vec<f32, 4>;
template<usize N>
[[mttr::builtin, gnu::pure]] auto lod(u32 idx, vec<f32, N> uv) noexcept -> vec<f32, 4>;
template<usize N>
[[mttr::builtin, gnu::pure]] auto load(u32 idx, vec<u32, N> xy, u32 lod) noexcept -> vec<f32, 4>;

}

namespace storage {

[[mttr::builtin, gnu::const]] auto size(u32 idx, u32 dims) noexcept -> vec<u32, 3>;
template<usize N>
[[mttr::builtin, gnu::pure]] auto fload(u32 idx, vec<u32, N> xy) noexcept -> vec<f32, 4>;
template<usize N>
[[mttr::builtin, gnu::pure]] auto sload(u32 idx, vec<u32, N> xy) noexcept -> vec<i32, 4>;
template<usize N>
[[mttr::builtin, gnu::pure]] auto uload(u32 idx, vec<u32, N> xy) noexcept -> vec<u32, 4>;
template<usize N>
[[mttr::builtin]] auto fstore(u32 idx, vec<u32, N> xy, vec<f32, 4> v) noexcept -> void;
template<usize N>
[[mttr::builtin]] auto sstore(u32 idx, vec<u32, N> xy, vec<i32, 4> v) noexcept -> void;
template<usize N>
[[mttr::builtin]] auto ustore(u32 idx, vec<u32, N> xy, vec<u32, 4> v) noexcept -> void;

}

}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
image<R, dims, usage, unique>::pixel::operator R() const noexcept {
    auto coord = [&] {
        if constexpr (dims == 2) return device::pack(uv2{xyzw[0], xyzw[1]});
        else return device::pack(uv3{xyzw[0], xyzw[1], xyzw[2]});
    }();
    if constexpr ((usage & storage) == 0) return device::unpack(device::image::sampled::load(u32(idx.sampled), coord, xyzw[3]));
    else if constexpr (std::same_as<R, fv4>) return device::unpack(device::image::storage::fload(u32(idx.storage) + xyzw[3], coord));
    else if constexpr (std::same_as<R, iv4>) return device::unpack(device::image::storage::sload(u32(idx.storage) + xyzw[3], coord));
    else return device::unpack(device::image::storage::uload(u32(idx.storage) + xyzw[3], coord));
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::pixel::operator=(R const& v) noexcept -> pixel& requires((usage & storage) != 0) {
    auto coord = [&] {
        if constexpr (dims == 2) return device::pack(uv2{xyzw[0], xyzw[1]});
        else return device::pack(uv3{xyzw[0], xyzw[1], xyzw[2]});
    }();
    if constexpr (std::same_as<R, fv4>) device::image::storage::fstore(u32(idx.storage) + xyzw[3], coord, device::pack(v));
    else if constexpr (std::same_as<R, iv4>) device::image::storage::sstore(u32(idx.storage) + xyzw[3], coord, device::pack(v));
    else device::image::storage::ustore(u32(idx.storage) + xyzw[3], coord, device::pack(v));
    return *this;
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::size(i32 mip) const noexcept -> uv3 {
    auto s = [&] {
        if constexpr ((usage & sampled) != 0) return device::image::sampled::size(u32(idx.sampled), u32(dims), u32(mip < 0 ? 0 : mip));
        else return device::image::storage::size(u32(idx.storage) + u32(mip < 0 ? 0 : mip), u32(dims));
    }();
    return device::unpack(s);
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::operator[](fv2 uv, fv4 duvdxy) const noexcept -> R requires(std::same_as<R, fv4> && (usage & sampled) != 0 && dims == 2) {
    return device::unpack(device::image::sampled::grad(u32(idx.sampled), device::pack(uv), device::pack(fv2{duvdxy[0], duvdxy[1]}), device::pack(fv2{duvdxy[2], duvdxy[3]})));
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::operator[](fv3 uvw) const noexcept -> R requires(std::same_as<R, fv4> && (usage & sampled) != 0) {
    auto coord = [&] {
        if constexpr (dims == 2) return device::pack(fv2{uvw[0], uvw[1]});
        else return device::pack(uvw);
    }();
    return device::unpack(device::image::sampled::lod(u32(idx.sampled), coord));
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::operator[](uv3 xyz) const noexcept -> R {
    auto xyzw = dims == 2 ? uv4{xyz[0], xyz[1], 0, xyz[2]} : uv4{xyz[0], xyz[1], xyz[2], 0};
    return R{pixel{idx, xyzw}};
}

}
