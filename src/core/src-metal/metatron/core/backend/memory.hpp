#pragma once
#include <metatron/core/backend/metal.hpp>
#include <metatron/core/stl/print.hpp>

namespace mttr::core {

struct memonc::contents final {
    recorder* r = nullptr;
    MTL::BlitCommandEncoder* enc = nullptr;
};

namespace mtlmem {

struct view final {
    u64 addr = 0;
    usize bytes = 0;
    heap kind = heap::coherent;
};

template<typename T, heap h, bool u>
auto make_view(span<buffer<T, h, u>> s) noexcept -> view {
    return {u64(s.buffer), s.size * sizeof(T), h};
}

auto copy(memonc::contents& m, view src, view dst) noexcept -> void;
auto copy(memonc::contents& m, view src, img::handle dst, u32 mip) noexcept -> void;
auto copy(memonc::contents& m, img::handle src, view dst, u32 mip) noexcept -> void;
auto copy(memonc::contents& m, img::handle src, img::handle dst, u32 mip) noexcept -> void;
auto generate_mipmap(memonc::contents& m, img::handle idx) noexcept -> void;

}

auto memonc::copy(contiguous auto src, contiguous auto dst) noexcept -> void {
    mtlmem::copy(*impl, mtlmem::make_view(src), mtlmem::make_view(dst));
}

auto memonc::copy(contiguous auto src, tiled auto const& dst, u32 mip) noexcept -> void {
    mtlmem::copy(*impl, mtlmem::make_view(src), dst.idx, mip);
}

auto memonc::copy(tiled auto const& src, contiguous auto dst, u32 mip) noexcept -> void {
    mtlmem::copy(*impl, src.idx, mtlmem::make_view(dst), mip);
}

auto memonc::copy(tiled auto const& src, tiled auto const& dst, u32 mip) noexcept -> void {
    mtlmem::copy(*impl, src.idx, dst.idx, mip);
}

auto memonc::generate_mipmap(filterable auto const& img) noexcept -> void {
    mtlmem::generate_mipmap(*impl, img.idx);
}

template<heap dst>
auto memonc::synchronize(dual auto) noexcept -> void requires(dst == heap::device || dst == heap::host) {}

}
