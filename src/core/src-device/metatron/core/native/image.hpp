#pragma once
#include <metatron/core/native/builtin.hpp>

namespace mttr::core {

namespace device::image {

namespace sampled {

[[mttr::builtin, gnu::const]] auto size(u32 idx, u32 dims, i32 mip) noexcept -> vec<u32, 3>;
[[mttr::builtin, gnu::pure]] auto grad(u32 idx, vec<f32, 2> uv, vec<f32, 4> duvdxy) noexcept -> vec<f32, 4>;
[[mttr::builtin, gnu::pure]] auto lod(u32 idx, u32 dims, vec<f32, 3> uvw) noexcept -> vec<f32, 4>;
[[mttr::builtin, gnu::pure]] auto load(u32 idx, u32 dims, vec<u32, 4> xyzw) noexcept -> vec<f32, 4>;

}

namespace storage {

[[mttr::builtin, gnu::const]] auto size(u32 idx, u32 dims) noexcept -> vec<u32, 3>;
[[mttr::builtin, gnu::pure]] auto fload(u32 idx, u32 dims, vec<u32, 4> xyzw) noexcept -> vec<f32, 4>;
[[mttr::builtin, gnu::pure]] auto sload(u32 idx, u32 dims, vec<u32, 4> xyzw) noexcept -> vec<i32, 4>;
[[mttr::builtin, gnu::pure]] auto uload(u32 idx, u32 dims, vec<u32, 4> xyzw) noexcept -> vec<u32, 4>;
[[mttr::builtin]] auto fstore(u32 idx, u32 dims, vec<u32, 4> xyzw, vec<f32, 4> v) noexcept -> void;
[[mttr::builtin]] auto sstore(u32 idx, u32 dims, vec<u32, 4> xyzw, vec<i32, 4> v) noexcept -> void;
[[mttr::builtin]] auto ustore(u32 idx, u32 dims, vec<u32, 4> xyzw, vec<u32, 4> v) noexcept -> void;

}

}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
image<R, dims, usage, unique>::pixel::operator R() const noexcept {
    auto coord = device::pack(uv4{xyzw});
    if constexpr ((usage & storage) == 0) return device::unpack(device::image::sampled::load(idx, u32(dims), coord));
    else if constexpr (std::same_as<R, fv4>) return device::unpack(device::image::storage::fload(idx, u32(dims), coord));
    else if constexpr (std::same_as<R, iv4>) return device::unpack(device::image::storage::sload(idx, u32(dims), coord));
    else return device::unpack(device::image::storage::uload(idx, u32(dims), coord));
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::pixel::operator=(R const& v) noexcept -> pixel& requires((usage & storage) != 0) {
    auto coord = device::pack(uv4{xyzw});
    if constexpr (std::same_as<R, fv4>) device::image::storage::fstore(idx, u32(dims), coord, device::pack(v));
    else if constexpr (std::same_as<R, iv4>) device::image::storage::sstore(idx, u32(dims), coord, device::pack(v));
    else device::image::storage::ustore(idx, u32(dims), coord, device::pack(v));
    return *this;
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::size(i32 mip) const noexcept -> uzv3 {
    auto s = [&] {
        if constexpr ((usage & sampled) != 0) return device::image::sampled::size(idx, u32(dims), mip);
        else return device::image::storage::size(idx, u32(dims));
    }();
    return {usize(s[0]), usize(s[1]), usize(s[2])};
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::operator[](fv2 uv, fv4 duvdxy) const noexcept -> R requires(std::same_as<R, fv4> && (usage & sampled) != 0 && dims == 2) {
    return device::unpack(device::image::sampled::grad(idx, device::pack(uv), device::pack(duvdxy)));
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::operator[](fv3 uvw) const noexcept -> R requires(std::same_as<R, fv4> && (usage & sampled) != 0) {
    return device::unpack(device::image::sampled::lod(idx, u32(dims), device::pack(uvw)));
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::operator[](uzv3 xyz) const noexcept -> R {
    auto xyzw = dims == 2 ? uzv4{xyz[0], xyz[1], 0, xyz[2]} : uzv4{xyz[0], xyz[1], xyz[2], 0};
    return R{pixel{idx, xyzw}};
}

}
