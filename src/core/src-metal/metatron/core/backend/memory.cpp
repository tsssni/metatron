#include <metatron/core/infra/memory.hpp>
#include <metatron/core/backend/context.hpp>
#include <algorithm>
#include <cstring>

namespace mttr::core {

memonc::memonc(recorder& r) noexcept
: impl(std::make_unique<contents>(&r, nullptr)) {
    auto pool = mtl::autorelease{};
    impl->enc = mtl::check(r.impl->cmd->blitCommandEncoder(), "metal blit command encoder");
    impl->enc->retain();
    impl->enc->waitForFence(r.impl->fence);
}

memonc::~memonc() noexcept {
    if (!impl || !impl->enc) return;
    impl->enc->updateFence(impl->r->impl->fence);
    impl->enc->endEncoding();
    impl->enc->release();
}

namespace mtlmem {

auto copy(memonc::contents& m, view src, view dst) noexcept -> void {
    auto bytes = std::min(src.bytes, dst.bytes);
    if (bytes == 0) return;
    auto d = mtlbuf::locate(dst.addr, dst.kind);
    if (!d) abort("unknown metal dst buffer: {:#x}", dst.addr);
    auto s = mtlbuf::locate(src.addr, src.kind);
    if (!s) {
        auto stage = buf<byte, heap::host>{bytes};
        std::memcpy((void*)stage.ptr, (void const*)uptr(src.addr), bytes);
        s = mtlbuf::locate(u64(uptr(stage.ptr)), heap::host);
        m.r->retain(std::move(stage));
    }

    m.enc->copyFromBuffer(s.device, s.offset, d.device, d.offset, bytes);
}

auto copy(memonc::contents& m, view src, img::handle dst_idx, u32 mip) noexcept -> void {
    if (src.bytes == 0) return;
    auto meta = mtlimg::get(dst_idx);
    auto fd = mtlimg::format(meta.format);
    auto mw = std::max(1u, meta.extent[0] >> mip);
    auto mh = std::max(1u, meta.extent[1] >> mip);
    auto md = meta.dims == 3 ? std::max(1u, meta.extent[2] >> mip) : 1u;

    auto bx = (mw + fd.block_w - 1u) / fd.block_w;
    auto by = (mh + fd.block_h - 1u) / fd.block_h;
    auto bpr = usize(bx) * usize(fd.block_bytes);
    auto bpi = bpr * usize(by);

    auto s = mtlbuf::locate(src.addr, src.kind);
    auto* src_buf = (MTL::Buffer*)nullptr;
    auto src_off = 0uz;
    if (s) {
        src_buf = s.device;
        src_off = s.offset;
    } else {
        auto stage = buf<byte, heap::host>{src.bytes};
        std::memcpy((void*)stage.ptr, (void const*)uptr(src.addr), src.bytes);
        auto st = mtlbuf::locate(u64(uptr(stage.ptr)), heap::host);
        src_buf = st.device;
        src_off = st.offset;
        m.r->retain(std::move(stage));
    }

    m.enc->copyFromBuffer(
        src_buf, src_off, bpr, bpi,
        MTL::Size::Make(mw, mh, md),
        meta.texture, 0, mip, MTL::Origin::Make(0, 0, 0)
    );
}

auto copy(memonc::contents& m, img::handle src_idx, view dst, u32 mip) noexcept -> void {
    if (dst.bytes == 0) return;
    auto meta = mtlimg::get(src_idx);
    auto fd = mtlimg::format(meta.format);
    auto mw = std::max(1u, meta.extent[0] >> mip);
    auto mh = std::max(1u, meta.extent[1] >> mip);
    auto md = meta.dims == 3 ? std::max(1u, meta.extent[2] >> mip) : 1u;

    auto d = mtlbuf::locate(dst.addr, dst.kind);
    if (!d) abort("unknown metal dst buffer: {:#x}", dst.addr);

    auto bx = (mw + fd.block_w - 1u) / fd.block_w;
    auto by = (mh + fd.block_h - 1u) / fd.block_h;
    auto bpr = usize(bx) * usize(fd.block_bytes);
    auto bpi = bpr * usize(by);

    m.enc->copyFromTexture(
        meta.texture, 0, mip, MTL::Origin::Make(0, 0, 0),
        MTL::Size::Make(mw, mh, md),
        d.device, d.offset, bpr, bpi
    );
}

auto copy(memonc::contents& m, img::handle src_idx, img::handle dst_idx, u32 mip) noexcept -> void {
    auto sm = mtlimg::get(src_idx);
    auto dm = mtlimg::get(dst_idx);
    auto mw = std::max(1u, std::min(sm.extent[0], dm.extent[0]) >> mip);
    auto mh = std::max(1u, std::min(sm.extent[1], dm.extent[1]) >> mip);
    auto md = sm.dims == 3 ? std::max(1u, std::min(sm.extent[2], dm.extent[2]) >> mip) : 1u;

    m.enc->copyFromTexture(
        sm.texture, 0, mip, MTL::Origin::Make(0, 0, 0),
        MTL::Size::Make(mw, mh, md),
        dm.texture, 0, mip, MTL::Origin::Make(0, 0, 0)
    );
}

auto generate_mipmap(memonc::contents& m, img::handle idx) noexcept -> void {
    auto meta = mtlimg::get(idx);
    if (meta.mips <= 1) return;
    m.enc->generateMipmaps(meta.texture);
}

}

}
