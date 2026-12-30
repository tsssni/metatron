#pragma once
#include <vector>

namespace mttr::core {

namespace img {

struct data final {
    uzv4 extent{0, 0, 1, 1};
    usize dims = 2;
    std::vector<std::vector<byte>> mips;

    auto (*load)(data const&, uv4 xyzw, void* out) noexcept -> void = nullptr;
    auto (*store)(data&, uv4 xyzw, void const* in) noexcept -> void = nullptr;

    auto size(i32 mip) const noexcept -> uv3;
    auto sample(fv2 uv, fv4 duvdxy) const noexcept -> fv4;
    auto sample(fv3 uvw, usize dims) const noexcept -> fv4;
};

auto at(handle idx) noexcept -> data*;
auto destroy(handle& idx) noexcept -> void;
auto update(handle& idx, VkFormat fmt, uv3 size, usize dims, u32 elem) noexcept -> void;

}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
image<R, dims, usage, unique>::pixel::operator R() const noexcept {
    auto v = R{};
    auto* d = img::at(idx);
    d->load(*d, xyzw, (void*)&v);
    return v;
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::pixel::operator=(R const& v) noexcept -> pixel& requires((usage & storage) != 0) {
    auto* d = img::at(idx);
    d->store(*d, xyzw, (void const*)&v);
    return *this;
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::destroy() noexcept -> void requires(unique) {
    img::destroy(idx);
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::update(VkFormat fmt, uv3 size, recorder&) noexcept -> void requires(unique) {
    auto constexpr elem = std::same_as<R, iv4> ? 1u : (std::same_as<R, uv4> ? 2u : 0u);
    img::update(idx, fmt, size, dims, elem);
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::size(i32 mip) const noexcept -> uv3 {
    return img::at(idx)->size(mip);
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::operator[](fv2 uv, fv4 duvdxy) const noexcept -> R requires(std::same_as<R, fv4> && (usage & sampled) != 0 && dims == 2) {
    return img::at(idx)->sample(uv, duvdxy);
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::operator[](fv3 uvw) const noexcept -> R requires(std::same_as<R, fv4> && (usage & sampled) != 0) {
    return img::at(idx)->sample(uvw, dims);
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::operator[](uv3 xyz) const noexcept -> R {
    auto v = R{};
    auto* d = img::at(idx);
    auto xyzw = dims == 2 ? uv4{xyz[0], xyz[1], 0, xyz[2]} : uv4{xyz[0], xyz[1], xyz[2], 0};
    d->load(*d, xyzw, (void*)&v);
    return v;
}

}
