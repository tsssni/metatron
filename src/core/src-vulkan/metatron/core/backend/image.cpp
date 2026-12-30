#include <metatron/core/infra/image.hpp>
#include <metatron/core/backend/context.hpp>
#include <metatron/core/stl/bitset.hpp>
#include <algorithm>
#include <array>
#include <bit>
#include <memory>
#include <utility>
#include <vector>

namespace mttr::core::vkimg {

struct data final {
    info meta{};
    VmaAllocation alloc = VK_NULL_HANDLE;
    VkImageView sampled_view = VK_NULL_HANDLE;
    std::vector<VkImageView> storage_views{};

    auto release(vkctx& ctx) noexcept -> void;
};

struct bank final {
    auto static constexpr cap = 65536uz;
    std::array<std::unique_ptr<data>, cap> slots{};
    bitset<cap> bits{};
};

struct pool final {
    bank sampled{};
    bank storage{};

    auto at(img::handle idx) const noexcept -> data*;
};

namespace {

auto storage = std::unique_ptr<pool>{};

}

auto data::release(vkctx& ctx) noexcept -> void {
    for (auto view : storage_views)
        if (view && view != sampled_view)
            vkDestroyImageView(ctx.device, view, nullptr);
    storage_views.clear();
    if (sampled_view)
        vkDestroyImageView(ctx.device, sampled_view, nullptr);
    if (meta.image)
        vmaDestroyImage(ctx.allocator, meta.image, alloc);
    sampled_view = VK_NULL_HANDLE;
    meta.image = VK_NULL_HANDLE;
    alloc = VK_NULL_HANDLE;
}

auto pool::at(img::handle idx) const noexcept -> data* {
    if (idx.sampled != maxv<u16>) return sampled.slots[idx.sampled].get();
    if (idx.storage != maxv<u16>) return storage.slots[idx.storage].get();
    return nullptr;
}

auto init(vkctx& ctx) noexcept -> void {
    storage = std::make_unique<pool>();
    storage->sampled.bits.limit = std::min(u32(maxv<u16>), ctx.sampled_cap);
    storage->storage.bits.limit = std::min(u32(maxv<u16>), ctx.storage_cap);
    ctx.images = storage.get();
}

auto destroy(img::handle& idx) noexcept -> void {
    if (!idx) return;
    auto& ctx = *context::instance().impl;
    auto& p = *ctx.images;
    auto dead = idx.sampled != maxv<u16>
        ? std::move(p.sampled.slots[idx.sampled])
        : std::move(p.storage.slots[idx.storage]);
    if (!dead) abort("destroying invalid vulkan image: {}:{}", idx.sampled, idx.storage);
    auto span = u32(dead->storage_views.size());
    dead->release(ctx);
    dead.reset();
    if (idx.sampled != maxv<u16>) p.sampled.bits.put(idx.sampled);
    if (idx.storage != maxv<u16>) p.storage.bits.put(idx.storage, span);
    idx = {};
}

auto update(img::handle& idx, uv3 extent, u32 dims, u32 usage, VkFormat fmt, recorder& r) noexcept -> void {
    auto& ctx = *context::instance().impl;
    auto w = std::max(1u, extent[0]);
    auto h = std::max(1u, extent[1]);
    auto d = dims == 3 ? std::max(1u, extent[2]) : 1u;
    auto mips = dims == 2 ? (extent[2] == 0 ? u32(std::bit_width(std::max(w, h))) : extent[2]) : 1u;

    auto vk_usage = VkImageUsageFlags{0}
        | VK_IMAGE_USAGE_TRANSFER_SRC_BIT
        | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (usage & 1u) vk_usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
    if (usage & 2u) vk_usage |= VK_IMAGE_USAGE_STORAGE_BIT;

    auto ii = VkImageCreateInfo{
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType = dims == 3 ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D,
        .format = fmt,
        .extent = {w, h, d},
        .mipLevels = mips,
        .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = vk_usage,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    auto ai = VmaAllocationCreateInfo{
        .usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE,
    };
    auto image = VkImage{};
    auto alloc = VmaAllocation{};
    check(vmaCreateImage(ctx.allocator, &ii, &ai, &image, &alloc, nullptr));

    auto make_view = [&](u32 base_mip, u32 levels) {
        auto vi = VkImageViewCreateInfo{
            .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .image = image,
            .viewType = dims == 3 ? VK_IMAGE_VIEW_TYPE_3D : VK_IMAGE_VIEW_TYPE_2D,
            .format = fmt,
            .subresourceRange = {
                .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                .baseMipLevel = base_mip,
                .levelCount = levels,
                .baseArrayLayer = 0,
                .layerCount = 1,
            },
        };
        auto view = VkImageView{};
        check(vkCreateImageView(ctx.device, &vi, nullptr, &view));
        return view;
    };

    auto sampled_view = (usage & 1u) ? make_view(0u, mips) : VkImageView{VK_NULL_HANDLE};
    auto storage_views = std::vector<VkImageView>{};
    if (usage & 2u) {
        storage_views.reserve(mips);
        if (sampled_view && mips == 1u) storage_views.push_back(sampled_view);
        else
            for (auto m = 0u; m < mips; ++m)
                storage_views.push_back(make_view(m, 1u));
    }

    auto next = std::make_unique<data>();
    next->meta = {
        .image = image,
        .extent = {w, h, d},
        .mips = mips,
        .dims = dims,
    };
    next->alloc = alloc;
    next->sampled_view = sampled_view;
    next->storage_views = std::move(storage_views);
    auto* raw = next.get();

    auto& p = *ctx.images;
    auto old = std::unique_ptr<data>{};
    auto old_wi = maxv<u16>;
    if (!idx) {
        if (usage & 1u) idx.sampled = u16(p.sampled.bits.take());
        if (usage & 2u) idx.storage = u16(p.storage.bits.take(mips));
        if (idx.sampled != maxv<u16>) p.sampled.slots[idx.sampled] = std::move(next);
        else p.storage.slots[idx.storage] = std::move(next);
    } else if (idx.sampled != maxv<u16>) {
        old = std::exchange(p.sampled.slots[idx.sampled], std::move(next));
        if (!old) abort("updating invalid vulkan image: {}:{}", idx.sampled, idx.storage);
        if (idx.storage != maxv<u16> && u32(old->storage_views.size()) != mips) {
            old_wi = idx.storage;
            idx.storage = u16(p.storage.bits.take(mips));
        }
    } else {
        old = std::move(p.storage.slots[idx.storage]);
        if (!old) abort("updating invalid vulkan image: {}:{}", idx.sampled, idx.storage);
        if (u32(old->storage_views.size()) != mips) {
            old_wi = idx.storage;
            idx.storage = u16(p.storage.bits.take(mips));
        }
        p.storage.slots[idx.storage] = std::move(next);
    }

    auto writes = std::array<VkWriteDescriptorSet, 2>{};
    auto si = VkDescriptorImageInfo{};
    auto sis = std::vector<VkDescriptorImageInfo>{};
    auto n = 0u;

    if (sampled_view) {
        si = {.imageView = sampled_view, .imageLayout = VK_IMAGE_LAYOUT_GENERAL};
        writes[n++] = {
            .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet = ctx.descriptor_set,
            .dstBinding = 0,
            .dstArrayElement = idx.sampled,
            .descriptorCount = 1,
            .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
            .pImageInfo = &si,
        };
    }

    if (!raw->storage_views.empty()) {
        sis.reserve(raw->storage_views.size());
        for (auto view : raw->storage_views)
            sis.push_back({.imageView = view, .imageLayout = VK_IMAGE_LAYOUT_GENERAL});
        writes[n++] = {
            .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet = ctx.descriptor_set,
            .dstBinding = 1,
            .dstArrayElement = idx.storage,
            .descriptorCount = u32(sis.size()),
            .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
            .pImageInfo = sis.data(),
        };
    }

    if (n > 0) vkUpdateDescriptorSets(ctx.device, n, writes.data(), 0, nullptr);
    auto barrier = VkImageMemoryBarrier2{
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
        .srcStageMask = VK_PIPELINE_STAGE_2_NONE,
        .srcAccessMask = VK_ACCESS_2_NONE,
        .dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
        .dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout = VK_IMAGE_LAYOUT_GENERAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = image,
        .subresourceRange = {
            .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
            .baseMipLevel = 0,
            .levelCount = mips,
            .baseArrayLayer = 0,
            .layerCount = 1,
        },
    };
    auto di = VkDependencyInfo{
        .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
        .imageMemoryBarrierCount = 1,
        .pImageMemoryBarriers = &barrier,
    };
    vkCmdPipelineBarrier2(r.impl->cmd, &di);
    if (old) {
        auto old_span = u32(old->storage_views.size());
        vkcmd::retain(r, [old = std::move(old), old_wi, old_span]() mutable noexcept {
            auto& c = *context::instance().impl;
            old->release(c);
            old.reset();
            if (old_wi != maxv<u16>) c.images->storage.bits.put(old_wi, old_span);
        });
    }
}

auto size(img::handle idx, i32 mip) noexcept -> uv3 {
    auto m = get(idx);
    auto w = mip < 0 ? m.extent[0] : std::max(1u, m.extent[0] >> u32(mip));
    auto h = mip < 0 ? m.extent[1] : std::max(1u, m.extent[1] >> u32(mip));
    auto d = mip < 0 ? m.extent[2] : (m.dims == 3 ? std::max(1u, m.extent[2] >> u32(mip)) : 1u);
    if (m.dims == 2) return {w, h, m.mips};
    return {w, h, d};
}

auto get(img::handle idx) noexcept -> info {
    auto* e = context::instance().impl->images->at(idx);
    if (!e) abort("invalid vulkan image index: {}:{}", idx.sampled, idx.storage);
    return e->meta;
}

auto clear(vkctx& ctx) noexcept -> void {
    if (!ctx.images) return;
    auto* p = ctx.images;
    for (auto& e : p->sampled.slots)
        if (e) {
            e->release(ctx);
            e.reset();
        }
    for (auto& e : p->storage.slots)
        if (e) {
            e->release(ctx);
            e.reset();
        }
    storage.reset();
    ctx.images = nullptr;
}

}

namespace mttr::core::img {

auto support(VkFormat fmt) noexcept -> bool {
    auto& ctx = *context::instance().impl;
    auto props = VkFormatProperties{};
    vkGetPhysicalDeviceFormatProperties(ctx.physical, fmt, &props);
    auto constexpr need = VkFormatFeatureFlags{0}
        | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT
        | VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    return (props.optimalTilingFeatures & need) == need;
}

}
