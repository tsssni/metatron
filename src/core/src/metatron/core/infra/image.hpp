#pragma once
#include <metatron/core/infra/vector.hpp>
#include <metatron/core/stl/array.hpp>
#include <metatron/core/stl/concept.hpp>
#include <vulkan/vulkan_core.h>
#include <utility>

namespace mttr::core {

struct recorder;

namespace img {

struct alignas(4) handle final {
    u16 sampled = maxv<u16>;
    u16 storage = maxv<u16>;

    explicit operator bool() const noexcept { return sampled != maxv<u16> || storage != maxv<u16>; }
};

auto support(VkFormat fmt) noexcept -> bool;

}

template<typename R, usize dims, usize usage>
concept imagable = array<fv4, iv4, uv4>::contains<R> && (dims == 2 || dims == 3) && usage > 0 && usage < 4;

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
struct image final {
    using handle = img::handle;
    auto static constexpr sampled = 1uz << 0;
    auto static constexpr storage = 1uz << 1;

    struct pixel final {
        handle idx{};
        uv4 xyzw;

        operator R() const noexcept;
        auto operator=(R const& v) noexcept -> pixel& requires((usage & storage) != 0);
    };

    handle idx{};
    image() noexcept = default;
    image(image const&) noexcept requires(!unique) = default;
    auto operator=(image const&) noexcept -> image& requires(!unique) = default;
    ~image() noexcept requires(!unique) = default;
    template<bool rhs_unique>
    image(image<R, dims, usage, rhs_unique> const& rhs) noexcept requires(!unique && rhs_unique);

    image(image const&) requires(unique) = delete;
    auto operator=(image const&) -> image& requires(unique) = delete;
    image(image&& rhs) noexcept requires(unique);
    auto operator=(image&& rhs) noexcept -> image& requires(unique);
    ~image() noexcept requires(unique);
    auto destroy() noexcept -> void requires(unique);

    auto update(VkFormat fmt, uv3 size, recorder& r) noexcept -> void requires(unique);
    auto size(i32 mip = -1) const noexcept -> uv3;
    auto operator[](fv2 uv, fv4 duvdxy) const noexcept -> R requires(std::same_as<R, fv4> && (usage & sampled) != 0 && dims == 2);
    auto operator[](fv3 uvw) const noexcept -> R requires(std::same_as<R, fv4> && (usage & sampled) != 0);
    auto operator[](uv3 xyz) noexcept -> pixel requires((usage & storage) != 0);
    auto operator[](uv3 xyz) const noexcept -> R;
    operator u32() const noexcept;
    explicit operator bool() const noexcept;
};

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
template<bool rhs_unique>
image<R, dims, usage, unique>::image(image<R, dims, usage, rhs_unique> const& rhs) noexcept requires(!unique && rhs_unique)
: idx(rhs.idx) {}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
image<R, dims, usage, unique>::image(image&& rhs) noexcept requires(unique)
: idx(std::exchange(rhs.idx, {})) {}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::operator=(image&& rhs) noexcept -> image& requires(unique) {
    if (this == &rhs) return *this;
    destroy();
    idx = std::exchange(rhs.idx, {});
    return *this;
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
image<R, dims, usage, unique>::~image() noexcept requires(unique) { destroy(); }

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::operator[](uv3 xyz) noexcept -> pixel requires((usage & storage) != 0) {
    auto xyzw = dims == 2 ? uv4{xyz[0], xyz[1], 0, xyz[2]} : uv4{xyz[0], xyz[1], xyz[2], 0};
    return {idx, xyzw};
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
image<R, dims, usage, unique>::operator u32() const noexcept {
    return u32(idx.sampled) | (u32(idx.storage) << 16);
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
image<R, dims, usage, unique>::operator bool() const noexcept { return bool(idx); }

template<typename I>
concept tiled = requires(I const* p) {
    []<typename R, usize dims, usize usage, bool unique>(image<R, dims, usage, unique> const*) {}(p);
};

template<typename I>
concept filterable = requires(I const* p) {
    []<usize dims, usize usage, bool unique>(image<fv4, dims, usage, unique> const*) {}(p);
};

}

namespace mttr {

template<usize dims, bool unique>
using ft = core::image<fv4, dims, 1, unique>;
template<usize dims, bool unique>
using ftw = core::image<fv4, dims, 3, unique>;
template<usize dims, bool unique>
using frw = core::image<fv4, dims, 2, unique>;
template<usize dims, bool unique>
using irw = core::image<iv4, dims, 2, unique>;
template<usize dims, bool unique>
using urw = core::image<uv4, dims, 2, unique>;

using ft2 = ft<2, true>;
using ft3 = ft<3, true>;
using ftw2 = ftw<2, true>;
using ftw3 = ftw<3, true>;
using frw2 = frw<2, true>;
using frw3 = frw<3, true>;
using irw2 = irw<2, true>;
using irw3 = irw<3, true>;
using urw2 = urw<2, true>;
using urw3 = urw<3, true>;

using ft2v = ft<2, false>;
using ft3v = ft<3, false>;
using ftw2v = ftw<2, false>;
using ftw3v = ftw<3, false>;
using frw2v = frw<2, false>;
using frw3v = frw<3, false>;
using irw2v = irw<2, false>;
using irw3v = irw<3, false>;
using urw2v = urw<2, false>;
using urw3v = urw<3, false>;

}

#include <metatron/core/backend/image.hpp>
#include <metatron/core/native/image.hpp>
