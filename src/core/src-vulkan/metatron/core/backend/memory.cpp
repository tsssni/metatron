#include <metatron/core/infra/memory.hpp>
#include <metatron/core/backend/context.hpp>
#include <algorithm>
#include <cstring>

namespace mttr::core {

memonc::memonc(recorder& r) noexcept
: impl(std::make_unique<contents>(&r)) {}

memonc::~memonc() noexcept = default;

namespace vkmem {

auto copy(recorder& r, view src, view dst) noexcept -> void {
    auto bytes = std::min(src.bytes, dst.bytes);
    if (bytes == 0) return;
    auto cmd = r.impl->cmd;
    auto d = vkbuf::locate(dst.addr, dst.kind);
    if (!d) abort("unknown vulkan dst buffer: {:#x}", dst.addr);
    auto s = vkbuf::locate(src.addr, src.kind);
    if (!s) {
        auto stage = buf<byte, heap::host>{bytes};
        std::memcpy((void*)stage.ptr, (void const*)uptr(src.addr), bytes);
        s = vkbuf::locate(u64(uptr(stage.ptr)), heap::host);
        r.retain(std::move(stage));
    }

    auto region = VkBufferCopy{
        .srcOffset = s.offset,
        .dstOffset = d.offset,
        .size = bytes,
    };
    vkCmdCopyBuffer(cmd, s.device, d.device, 1, &region);
    vkcmd::barrier(
        cmd,
        VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
        VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT
    );
}

auto copy(recorder& r, view src, img::handle dst_idx, u32 mip) noexcept -> void {
    if (src.bytes == 0) return;
    auto cmd = r.impl->cmd;

    auto meta = vkimg::get(dst_idx);
    auto mw = std::max(1u, meta.extent[0] >> mip);
    auto mh = std::max(1u, meta.extent[1] >> mip);
    auto md = meta.dims == 3 ? std::max(1u, meta.extent[2] >> mip) : 1u;

    auto s = vkbuf::locate(src.addr, src.kind);
    auto src_buf = VkBuffer{VK_NULL_HANDLE};
    auto src_off = 0uz;

    if (s) {
        src_buf = s.device;
        src_off = s.offset;
    } else {
        auto stage = buf<byte, heap::host>{src.bytes};
        std::memcpy((void*)stage.ptr, (void const*)uptr(src.addr), src.bytes);
        auto st = vkbuf::locate(u64(uptr(stage.ptr)), heap::host);
        src_buf = st.device;
        src_off = st.offset;
        r.retain(std::move(stage));
    }

    auto region = VkBufferImageCopy{
        .bufferOffset = src_off,
        .bufferRowLength = 0,
        .bufferImageHeight = 0,
        .imageSubresource = {
            .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
            .mipLevel = mip,
            .baseArrayLayer = 0,
            .layerCount = 1,
        },
        .imageOffset = {0, 0, 0},
        .imageExtent = {mw, mh, md},
    };
    vkCmdCopyBufferToImage(cmd, src_buf, meta.image, VK_IMAGE_LAYOUT_GENERAL, 1, &region);
    vkcmd::barrier(
        cmd,
        VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
        VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT
    );
}

auto copy(recorder& r, img::handle src_idx, view dst, u32 mip) noexcept -> void {
    if (dst.bytes == 0) return;
    auto cmd = r.impl->cmd;

    auto meta = vkimg::get(src_idx);
    auto mw = std::max(1u, meta.extent[0] >> mip);
    auto mh = std::max(1u, meta.extent[1] >> mip);
    auto md = meta.dims == 3 ? std::max(1u, meta.extent[2] >> mip) : 1u;
    auto d = vkbuf::locate(dst.addr, dst.kind);
    if (!d) abort("unknown vulkan dst buffer: {:#x}", dst.addr);

    auto region = VkBufferImageCopy{
        .bufferOffset = d.offset,
        .bufferRowLength = 0,
        .bufferImageHeight = 0,
        .imageSubresource = {
            .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
            .mipLevel = mip,
            .baseArrayLayer = 0,
            .layerCount = 1,
        },
        .imageOffset = {0, 0, 0},
        .imageExtent = {mw, mh, md},
    };
    vkCmdCopyImageToBuffer(cmd, meta.image, VK_IMAGE_LAYOUT_GENERAL, d.device, 1, &region);
    vkcmd::barrier(
        cmd,
        VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
        VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT | VK_PIPELINE_STAGE_2_HOST_BIT,
        VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT | VK_ACCESS_2_HOST_READ_BIT
    );
}

auto copy(recorder& r, img::handle src_idx, img::handle dst_idx, u32 mip) noexcept -> void {
    auto cmd = r.impl->cmd;

    auto sm = vkimg::get(src_idx);
    auto dm = vkimg::get(dst_idx);
    auto mw = std::max(1u, std::min(sm.extent[0], dm.extent[0]) >> mip);
    auto mh = std::max(1u, std::min(sm.extent[1], dm.extent[1]) >> mip);
    auto md = sm.dims == 3 ? std::max(1u, std::min(sm.extent[2], dm.extent[2]) >> mip) : 1u;

    auto region = VkImageCopy{
        .srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, mip, 0, 1},
        .srcOffset = {0, 0, 0},
        .dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, mip, 0, 1},
        .dstOffset = {0, 0, 0},
        .extent = {mw, mh, md},
    };
    vkCmdCopyImage(cmd, sm.image, VK_IMAGE_LAYOUT_GENERAL, dm.image, VK_IMAGE_LAYOUT_GENERAL, 1, &region);
    vkcmd::barrier(
        cmd,
        VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
        VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT
    );
}

auto generate_mipmap(recorder& r, img::handle idx) noexcept -> void {
    auto cmd = r.impl->cmd;

    auto meta = vkimg::get(idx);
    if (meta.mips <= 1) return;

    for (auto m = 1u; m < meta.mips; ++m) {
        auto pw = i32(std::max(1u, meta.extent[0] >> (m - 1)));
        auto ph = i32(std::max(1u, meta.extent[1] >> (m - 1)));
        auto pd = meta.dims == 3 ? i32(std::max(1u, meta.extent[2] >> (m - 1))) : 1;
        auto cw = i32(std::max(1u, meta.extent[0] >> m));
        auto ch = i32(std::max(1u, meta.extent[1] >> m));
        auto cd = meta.dims == 3 ? i32(std::max(1u, meta.extent[2] >> m)) : 1;

        auto region = VkImageBlit{
            .srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, m - 1, 0, 1},
            .srcOffsets = {{0, 0, 0}, {pw, ph, pd}},
            .dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, m, 0, 1},
            .dstOffsets = {{0, 0, 0}, {cw, ch, cd}},
        };
        vkCmdBlitImage(cmd, meta.image, VK_IMAGE_LAYOUT_GENERAL, meta.image, VK_IMAGE_LAYOUT_GENERAL, 1, &region, VK_FILTER_LINEAR);
        vkcmd::barrier(
            cmd,
            VK_PIPELINE_STAGE_2_BLIT_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
            VK_PIPELINE_STAGE_2_BLIT_BIT | VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
            VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT
        );
    }
}

auto synchronize(recorder& r, view target, heap dst) noexcept -> void {
    if (target.bytes == 0) return;
    auto cmd = r.impl->cmd;
    auto s = vkbuf::locate(target.addr, target.kind);
    if (!s || !s.host) abort("unknown or non-twin vulkan buffer: {:#x}", target.addr);
    auto to_device = dst == heap::device;
    auto src_buf = to_device ? s.host : s.device;
    auto dst_buf = to_device ? s.device : s.host;

    auto region = VkBufferCopy{
        .srcOffset = s.offset,
        .dstOffset = s.offset,
        .size = target.bytes,
    };
    vkCmdCopyBuffer(cmd, src_buf, dst_buf, 1, &region);
    vkcmd::barrier(
        cmd,
        VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
        to_device ? VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT : (VK_PIPELINE_STAGE_2_HOST_BIT | VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT),
        to_device ? (VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT) : (VK_ACCESS_2_HOST_READ_BIT | VK_ACCESS_2_MEMORY_READ_BIT)
    );
}

}

}
