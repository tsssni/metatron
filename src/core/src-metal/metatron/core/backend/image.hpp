#pragma once
#include <metatron/core/backend/metal.hpp>
#include <metatron/core/infra/command.hpp>
#include <metatron/core/stl/print.hpp>

namespace mttr::core {

namespace mtlimg {

struct pool;

struct format_desc final {
    MTL::PixelFormat pixel = MTL::PixelFormatInvalid;
    u32 block_w = 1;
    u32 block_h = 1;
    u32 block_bytes = 0;
};

struct info final {
    MTL::Texture* texture = nullptr;
    uv3 extent{};
    u32 mips = 1;
    u32 dims = 2;
    VkFormat format = VK_FORMAT_UNDEFINED;
};

auto init(mtlctx& ctx) noexcept -> void;
auto clear(mtlctx& ctx) noexcept -> void;
auto destroy(img::handle& idx) noexcept -> void;
auto update(img::handle& idx, uv3 extent, u32 dims, u32 usage, VkFormat fmt, recorder& r) noexcept -> void;
auto size(img::handle idx, i32 mip) noexcept -> uv3;
auto get(img::handle idx) noexcept -> info;
auto format(VkFormat fmt) noexcept -> format_desc;

}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
image<R, dims, usage, unique>::pixel::operator R() const noexcept {
    abort("metal image::pixel load not implemented on host");
    return {};
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::pixel::operator=(R const&) noexcept -> pixel& requires((usage & storage) != 0) {
    abort("metal image::pixel store not implemented on host");
    return *this;
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::destroy() noexcept -> void requires(unique) {
    mtlimg::destroy(idx);
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::update(VkFormat fmt, uv3 size, recorder& r) noexcept -> void requires(unique) {
    mtlimg::update(idx, size, u32(dims), u32(usage), fmt, r);
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::size(i32 mip) const noexcept -> uv3 {
    return mtlimg::size(idx, mip);
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::operator[](fv2, fv4) const noexcept -> R requires(std::same_as<R, fv4> && (usage & sampled) != 0 && dims == 2) {
    abort("metal image::sample not implemented on host");
    return {};
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::operator[](fv3) const noexcept -> R requires(std::same_as<R, fv4> && (usage & sampled) != 0) {
    abort("metal image::sample not implemented on host");
    return {};
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::operator[](uv3) const noexcept -> R {
    abort("metal image::load not implemented on host");
    return {};
}

}
