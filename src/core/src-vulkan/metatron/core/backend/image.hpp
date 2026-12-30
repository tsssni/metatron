#pragma once
#include <metatron/core/stl/print.hpp>

namespace mttr::core {

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
image<R, dims, usage, unique>::pixel::operator R() const noexcept {
    abort("vulkan image::pixel load not implemented on host");
    return {};
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::pixel::operator=(R const&) noexcept -> pixel& requires((usage & storage) != 0) {
    abort("vulkan image::pixel store not implemented on host");
    return *this;
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::destroy() noexcept -> void requires(unique) {
    idx = maxv<u32>;
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
template<typename S, encoding E>
auto image<R, dims, usage, unique>::update(uv3) noexcept -> void requires encodable<S, E, R, dims, usage, unique> {
    abort("vulkan image::update not implemented yet");
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::size(i32) const noexcept -> uv3 {
    abort("vulkan image::size not implemented yet");
    return {};
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::operator[](fv2, fv4) const noexcept -> R requires(std::same_as<R, fv4> && (usage & sampled) != 0 && dims == 2) {
    abort("vulkan image::sample not implemented on host");
    return {};
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::operator[](fv3) const noexcept -> R requires(std::same_as<R, fv4> && (usage & sampled) != 0) {
    abort("vulkan image::sample not implemented on host");
    return {};
}

template<typename R, usize dims, usize usage, bool unique>
requires imagable<R, dims, usage>
auto image<R, dims, usage, unique>::operator[](uv3) const noexcept -> R {
    abort("vulkan image::load not implemented on host");
    return {};
}

}
