#pragma once
#include <metatron/core/stl/print.hpp>

namespace mttr::core {

struct memonc::contents final {
    recorder* r;
};

auto memonc::copy(contiguous auto, contiguous auto) noexcept -> void {
    abort("vulkan memonc::copy not implemented yet");
}

auto memonc::copy(contiguous auto, tiled auto const&, u32) noexcept -> void {
    abort("vulkan memonc::copy not implemented yet");
}

auto memonc::copy(tiled auto const&, contiguous auto, u32) noexcept -> void {
    abort("vulkan memonc::copy not implemented yet");
}

auto memonc::copy(tiled auto const&, tiled auto const&, u32) noexcept -> void {
    abort("vulkan memonc::copy not implemented yet");
}

auto memonc::generate_mipmap(filterable auto const&) noexcept -> void {
    abort("vulkan memonc::generate_mipmap not implemented yet");
}

template<heap dst>
auto memonc::synchronize(dual auto) noexcept -> void requires(dst == heap::device || dst == heap::host) {
    abort("vulkan memonc::synchronize not implemented yet");
}

}
