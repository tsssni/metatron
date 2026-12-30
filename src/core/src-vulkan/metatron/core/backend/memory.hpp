#pragma once
#include <metatron/core/stl/print.hpp>

namespace mttr::core {

struct memonc::contents final {
    recorder* r;
};

namespace vkmem {

struct view final {
    u64 addr = 0;
    usize bytes = 0;
    heap kind = heap::coherent;
};

template<typename T, heap h, bool u>
auto make_view(span<buffer<T, h, u>> s) noexcept -> view {
    return {u64(s.buffer), s.size * sizeof(T), h};
}

auto copy(recorder& r, view src, view dst) noexcept -> void;
auto copy(recorder& r, view src, img::handle dst, u32 mip) noexcept -> void;
auto copy(recorder& r, img::handle src, view dst, u32 mip) noexcept -> void;
auto copy(recorder& r, img::handle src, img::handle dst, u32 mip) noexcept -> void;
auto generate_mipmap(recorder& r, img::handle idx) noexcept -> void;
auto synchronize(recorder& r, view target, heap dst) noexcept -> void;

}

auto memonc::copy(contiguous auto src, contiguous auto dst) noexcept -> void {
    vkmem::copy(*impl->r, vkmem::make_view(src), vkmem::make_view(dst));
}

auto memonc::copy(contiguous auto src, tiled auto const& dst, u32 mip) noexcept -> void {
    vkmem::copy(*impl->r, vkmem::make_view(src), dst.idx, mip);
}

auto memonc::copy(tiled auto const& src, contiguous auto dst, u32 mip) noexcept -> void {
    vkmem::copy(*impl->r, src.idx, vkmem::make_view(dst), mip);
}

auto memonc::copy(tiled auto const& src, tiled auto const& dst, u32 mip) noexcept -> void {
    vkmem::copy(*impl->r, src.idx, dst.idx, mip);
}

auto memonc::generate_mipmap(filterable auto const& img) noexcept -> void {
    vkmem::generate_mipmap(*impl->r, img.idx);
}

template<heap dst>
auto memonc::synchronize(dual auto target) noexcept -> void requires(dst == heap::device || dst == heap::host) {
    vkmem::synchronize(*impl->r, vkmem::make_view(target), dst);
}

}
