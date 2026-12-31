#include <metatron/core/infra/image.hpp>
#include <metatron/core/backend/context.hpp>
#include <metatron/core/stl/bitset.hpp>
#include <algorithm>
#include <array>
#include <bit>
#include <memory>
#include <utility>
#include <vector>

namespace mttr::core::mtlimg {

struct data final {
    info meta{};
    std::vector<MTL::Texture*> storage_views{};

    auto release(mtlctx& ctx) noexcept -> void;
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

auto bc(VkFormat fmt) noexcept -> bool {
    return fmt >= VK_FORMAT_BC1_RGB_UNORM_BLOCK && fmt <= VK_FORMAT_BC7_SRGB_BLOCK;
}

auto astc_hdr(VkFormat fmt) noexcept -> bool {
    return fmt >= VK_FORMAT_ASTC_4x4_SFLOAT_BLOCK && fmt <= VK_FORMAT_ASTC_12x12_SFLOAT_BLOCK;
}

auto astc_or_etc(VkFormat fmt) noexcept -> bool {
    return (fmt >= VK_FORMAT_ETC2_R8G8B8_UNORM_BLOCK && fmt <= VK_FORMAT_ASTC_12x12_SRGB_BLOCK);
}

}

auto format(VkFormat fmt) noexcept -> format_desc {
    switch (fmt) {
    case VK_FORMAT_R8_UNORM:
        return {MTL::PixelFormatR8Unorm, 1, 1, 1};
    case VK_FORMAT_R8_SNORM:
        return {MTL::PixelFormatR8Snorm, 1, 1, 1};
    case VK_FORMAT_R8_UINT:
        return {MTL::PixelFormatR8Uint, 1, 1, 1};
    case VK_FORMAT_R8_SINT:
        return {MTL::PixelFormatR8Sint, 1, 1, 1};
    case VK_FORMAT_R8_SRGB:
        return {MTL::PixelFormatR8Unorm_sRGB, 1, 1, 1};
    case VK_FORMAT_R8G8_UNORM:
        return {MTL::PixelFormatRG8Unorm, 1, 1, 2};
    case VK_FORMAT_R8G8_SNORM:
        return {MTL::PixelFormatRG8Snorm, 1, 1, 2};
    case VK_FORMAT_R8G8_UINT:
        return {MTL::PixelFormatRG8Uint, 1, 1, 2};
    case VK_FORMAT_R8G8_SINT:
        return {MTL::PixelFormatRG8Sint, 1, 1, 2};
    case VK_FORMAT_R8G8_SRGB:
        return {MTL::PixelFormatRG8Unorm_sRGB, 1, 1, 2};
    case VK_FORMAT_R8G8B8A8_UNORM:
        return {MTL::PixelFormatRGBA8Unorm, 1, 1, 4};
    case VK_FORMAT_R8G8B8A8_SNORM:
        return {MTL::PixelFormatRGBA8Snorm, 1, 1, 4};
    case VK_FORMAT_R8G8B8A8_UINT:
        return {MTL::PixelFormatRGBA8Uint, 1, 1, 4};
    case VK_FORMAT_R8G8B8A8_SINT:
        return {MTL::PixelFormatRGBA8Sint, 1, 1, 4};
    case VK_FORMAT_R8G8B8A8_SRGB:
        return {MTL::PixelFormatRGBA8Unorm_sRGB, 1, 1, 4};
    case VK_FORMAT_B8G8R8A8_UNORM:
        return {MTL::PixelFormatBGRA8Unorm, 1, 1, 4};
    case VK_FORMAT_B8G8R8A8_SRGB:
        return {MTL::PixelFormatBGRA8Unorm_sRGB, 1, 1, 4};
    case VK_FORMAT_R16_UNORM:
        return {MTL::PixelFormatR16Unorm, 1, 1, 2};
    case VK_FORMAT_R16_SNORM:
        return {MTL::PixelFormatR16Snorm, 1, 1, 2};
    case VK_FORMAT_R16_UINT:
        return {MTL::PixelFormatR16Uint, 1, 1, 2};
    case VK_FORMAT_R16_SINT:
        return {MTL::PixelFormatR16Sint, 1, 1, 2};
    case VK_FORMAT_R16_SFLOAT:
        return {MTL::PixelFormatR16Float, 1, 1, 2};
    case VK_FORMAT_R16G16_UNORM:
        return {MTL::PixelFormatRG16Unorm, 1, 1, 4};
    case VK_FORMAT_R16G16_SNORM:
        return {MTL::PixelFormatRG16Snorm, 1, 1, 4};
    case VK_FORMAT_R16G16_UINT:
        return {MTL::PixelFormatRG16Uint, 1, 1, 4};
    case VK_FORMAT_R16G16_SINT:
        return {MTL::PixelFormatRG16Sint, 1, 1, 4};
    case VK_FORMAT_R16G16_SFLOAT:
        return {MTL::PixelFormatRG16Float, 1, 1, 4};
    case VK_FORMAT_R16G16B16A16_UNORM:
        return {MTL::PixelFormatRGBA16Unorm, 1, 1, 8};
    case VK_FORMAT_R16G16B16A16_SNORM:
        return {MTL::PixelFormatRGBA16Snorm, 1, 1, 8};
    case VK_FORMAT_R16G16B16A16_UINT:
        return {MTL::PixelFormatRGBA16Uint, 1, 1, 8};
    case VK_FORMAT_R16G16B16A16_SINT:
        return {MTL::PixelFormatRGBA16Sint, 1, 1, 8};
    case VK_FORMAT_R16G16B16A16_SFLOAT:
        return {MTL::PixelFormatRGBA16Float, 1, 1, 8};
    case VK_FORMAT_R32_UINT:
        return {MTL::PixelFormatR32Uint, 1, 1, 4};
    case VK_FORMAT_R32_SINT:
        return {MTL::PixelFormatR32Sint, 1, 1, 4};
    case VK_FORMAT_R32_SFLOAT:
        return {MTL::PixelFormatR32Float, 1, 1, 4};
    case VK_FORMAT_R32G32_UINT:
        return {MTL::PixelFormatRG32Uint, 1, 1, 8};
    case VK_FORMAT_R32G32_SINT:
        return {MTL::PixelFormatRG32Sint, 1, 1, 8};
    case VK_FORMAT_R32G32_SFLOAT:
        return {MTL::PixelFormatRG32Float, 1, 1, 8};
    case VK_FORMAT_R32G32B32A32_UINT:
        return {MTL::PixelFormatRGBA32Uint, 1, 1, 16};
    case VK_FORMAT_R32G32B32A32_SINT:
        return {MTL::PixelFormatRGBA32Sint, 1, 1, 16};
    case VK_FORMAT_R32G32B32A32_SFLOAT:
        return {MTL::PixelFormatRGBA32Float, 1, 1, 16};
    case VK_FORMAT_B5G6R5_UNORM_PACK16:
        return {MTL::PixelFormatB5G6R5Unorm, 1, 1, 2};
    case VK_FORMAT_A2B10G10R10_UNORM_PACK32:
        return {MTL::PixelFormatRGB10A2Unorm, 1, 1, 4};
    case VK_FORMAT_A2B10G10R10_UINT_PACK32:
        return {MTL::PixelFormatRGB10A2Uint, 1, 1, 4};
    case VK_FORMAT_B10G11R11_UFLOAT_PACK32:
        return {MTL::PixelFormatRG11B10Float, 1, 1, 4};
    case VK_FORMAT_E5B9G9R9_UFLOAT_PACK32:
        return {MTL::PixelFormatRGB9E5Float, 1, 1, 4};
    case VK_FORMAT_BC1_RGBA_UNORM_BLOCK:
        return {MTL::PixelFormatBC1_RGBA, 4, 4, 8};
    case VK_FORMAT_BC1_RGBA_SRGB_BLOCK:
        return {MTL::PixelFormatBC1_RGBA_sRGB, 4, 4, 8};
    case VK_FORMAT_BC2_UNORM_BLOCK:
        return {MTL::PixelFormatBC2_RGBA, 4, 4, 16};
    case VK_FORMAT_BC2_SRGB_BLOCK:
        return {MTL::PixelFormatBC2_RGBA_sRGB, 4, 4, 16};
    case VK_FORMAT_BC3_UNORM_BLOCK:
        return {MTL::PixelFormatBC3_RGBA, 4, 4, 16};
    case VK_FORMAT_BC3_SRGB_BLOCK:
        return {MTL::PixelFormatBC3_RGBA_sRGB, 4, 4, 16};
    case VK_FORMAT_BC4_UNORM_BLOCK:
        return {MTL::PixelFormatBC4_RUnorm, 4, 4, 8};
    case VK_FORMAT_BC4_SNORM_BLOCK:
        return {MTL::PixelFormatBC4_RSnorm, 4, 4, 8};
    case VK_FORMAT_BC5_UNORM_BLOCK:
        return {MTL::PixelFormatBC5_RGUnorm, 4, 4, 16};
    case VK_FORMAT_BC5_SNORM_BLOCK:
        return {MTL::PixelFormatBC5_RGSnorm, 4, 4, 16};
    case VK_FORMAT_BC6H_UFLOAT_BLOCK:
        return {MTL::PixelFormatBC6H_RGBUfloat, 4, 4, 16};
    case VK_FORMAT_BC6H_SFLOAT_BLOCK:
        return {MTL::PixelFormatBC6H_RGBFloat, 4, 4, 16};
    case VK_FORMAT_BC7_UNORM_BLOCK:
        return {MTL::PixelFormatBC7_RGBAUnorm, 4, 4, 16};
    case VK_FORMAT_BC7_SRGB_BLOCK:
        return {MTL::PixelFormatBC7_RGBAUnorm_sRGB, 4, 4, 16};
    case VK_FORMAT_ETC2_R8G8B8_UNORM_BLOCK:
        return {MTL::PixelFormatETC2_RGB8, 4, 4, 8};
    case VK_FORMAT_ETC2_R8G8B8_SRGB_BLOCK:
        return {MTL::PixelFormatETC2_RGB8_sRGB, 4, 4, 8};
    case VK_FORMAT_ETC2_R8G8B8A1_UNORM_BLOCK:
        return {MTL::PixelFormatETC2_RGB8A1, 4, 4, 8};
    case VK_FORMAT_ETC2_R8G8B8A1_SRGB_BLOCK:
        return {MTL::PixelFormatETC2_RGB8A1_sRGB, 4, 4, 8};
    case VK_FORMAT_ETC2_R8G8B8A8_UNORM_BLOCK:
        return {MTL::PixelFormatEAC_RGBA8, 4, 4, 16};
    case VK_FORMAT_ETC2_R8G8B8A8_SRGB_BLOCK:
        return {MTL::PixelFormatEAC_RGBA8_sRGB, 4, 4, 16};
    case VK_FORMAT_EAC_R11_UNORM_BLOCK:
        return {MTL::PixelFormatEAC_R11Unorm, 4, 4, 8};
    case VK_FORMAT_EAC_R11_SNORM_BLOCK:
        return {MTL::PixelFormatEAC_R11Snorm, 4, 4, 8};
    case VK_FORMAT_EAC_R11G11_UNORM_BLOCK:
        return {MTL::PixelFormatEAC_RG11Unorm, 4, 4, 16};
    case VK_FORMAT_EAC_R11G11_SNORM_BLOCK:
        return {MTL::PixelFormatEAC_RG11Snorm, 4, 4, 16};
    case VK_FORMAT_ASTC_4x4_UNORM_BLOCK:
        return {MTL::PixelFormatASTC_4x4_LDR, 4, 4, 16};
    case VK_FORMAT_ASTC_4x4_SRGB_BLOCK:
        return {MTL::PixelFormatASTC_4x4_sRGB, 4, 4, 16};
    case VK_FORMAT_ASTC_4x4_SFLOAT_BLOCK:
        return {MTL::PixelFormatASTC_4x4_HDR, 4, 4, 16};
    case VK_FORMAT_ASTC_5x4_UNORM_BLOCK:
        return {MTL::PixelFormatASTC_5x4_LDR, 5, 4, 16};
    case VK_FORMAT_ASTC_5x4_SRGB_BLOCK:
        return {MTL::PixelFormatASTC_5x4_sRGB, 5, 4, 16};
    case VK_FORMAT_ASTC_5x4_SFLOAT_BLOCK:
        return {MTL::PixelFormatASTC_5x4_HDR, 5, 4, 16};
    case VK_FORMAT_ASTC_5x5_UNORM_BLOCK:
        return {MTL::PixelFormatASTC_5x5_LDR, 5, 5, 16};
    case VK_FORMAT_ASTC_5x5_SRGB_BLOCK:
        return {MTL::PixelFormatASTC_5x5_sRGB, 5, 5, 16};
    case VK_FORMAT_ASTC_5x5_SFLOAT_BLOCK:
        return {MTL::PixelFormatASTC_5x5_HDR, 5, 5, 16};
    case VK_FORMAT_ASTC_6x5_UNORM_BLOCK:
        return {MTL::PixelFormatASTC_6x5_LDR, 6, 5, 16};
    case VK_FORMAT_ASTC_6x5_SRGB_BLOCK:
        return {MTL::PixelFormatASTC_6x5_sRGB, 6, 5, 16};
    case VK_FORMAT_ASTC_6x5_SFLOAT_BLOCK:
        return {MTL::PixelFormatASTC_6x5_HDR, 6, 5, 16};
    case VK_FORMAT_ASTC_6x6_UNORM_BLOCK:
        return {MTL::PixelFormatASTC_6x6_LDR, 6, 6, 16};
    case VK_FORMAT_ASTC_6x6_SRGB_BLOCK:
        return {MTL::PixelFormatASTC_6x6_sRGB, 6, 6, 16};
    case VK_FORMAT_ASTC_6x6_SFLOAT_BLOCK:
        return {MTL::PixelFormatASTC_6x6_HDR, 6, 6, 16};
    case VK_FORMAT_ASTC_8x5_UNORM_BLOCK:
        return {MTL::PixelFormatASTC_8x5_LDR, 8, 5, 16};
    case VK_FORMAT_ASTC_8x5_SRGB_BLOCK:
        return {MTL::PixelFormatASTC_8x5_sRGB, 8, 5, 16};
    case VK_FORMAT_ASTC_8x5_SFLOAT_BLOCK:
        return {MTL::PixelFormatASTC_8x5_HDR, 8, 5, 16};
    case VK_FORMAT_ASTC_8x6_UNORM_BLOCK:
        return {MTL::PixelFormatASTC_8x6_LDR, 8, 6, 16};
    case VK_FORMAT_ASTC_8x6_SRGB_BLOCK:
        return {MTL::PixelFormatASTC_8x6_sRGB, 8, 6, 16};
    case VK_FORMAT_ASTC_8x6_SFLOAT_BLOCK:
        return {MTL::PixelFormatASTC_8x6_HDR, 8, 6, 16};
    case VK_FORMAT_ASTC_8x8_UNORM_BLOCK:
        return {MTL::PixelFormatASTC_8x8_LDR, 8, 8, 16};
    case VK_FORMAT_ASTC_8x8_SRGB_BLOCK:
        return {MTL::PixelFormatASTC_8x8_sRGB, 8, 8, 16};
    case VK_FORMAT_ASTC_8x8_SFLOAT_BLOCK:
        return {MTL::PixelFormatASTC_8x8_HDR, 8, 8, 16};
    case VK_FORMAT_ASTC_10x5_UNORM_BLOCK:
        return {MTL::PixelFormatASTC_10x5_LDR, 10, 5, 16};
    case VK_FORMAT_ASTC_10x5_SRGB_BLOCK:
        return {MTL::PixelFormatASTC_10x5_sRGB, 10, 5, 16};
    case VK_FORMAT_ASTC_10x5_SFLOAT_BLOCK:
        return {MTL::PixelFormatASTC_10x5_HDR, 10, 5, 16};
    case VK_FORMAT_ASTC_10x6_UNORM_BLOCK:
        return {MTL::PixelFormatASTC_10x6_LDR, 10, 6, 16};
    case VK_FORMAT_ASTC_10x6_SRGB_BLOCK:
        return {MTL::PixelFormatASTC_10x6_sRGB, 10, 6, 16};
    case VK_FORMAT_ASTC_10x6_SFLOAT_BLOCK:
        return {MTL::PixelFormatASTC_10x6_HDR, 10, 6, 16};
    case VK_FORMAT_ASTC_10x8_UNORM_BLOCK:
        return {MTL::PixelFormatASTC_10x8_LDR, 10, 8, 16};
    case VK_FORMAT_ASTC_10x8_SRGB_BLOCK:
        return {MTL::PixelFormatASTC_10x8_sRGB, 10, 8, 16};
    case VK_FORMAT_ASTC_10x8_SFLOAT_BLOCK:
        return {MTL::PixelFormatASTC_10x8_HDR, 10, 8, 16};
    case VK_FORMAT_ASTC_10x10_UNORM_BLOCK:
        return {MTL::PixelFormatASTC_10x10_LDR, 10, 10, 16};
    case VK_FORMAT_ASTC_10x10_SRGB_BLOCK:
        return {MTL::PixelFormatASTC_10x10_sRGB, 10, 10, 16};
    case VK_FORMAT_ASTC_10x10_SFLOAT_BLOCK:
        return {MTL::PixelFormatASTC_10x10_HDR, 10, 10, 16};
    case VK_FORMAT_ASTC_12x10_UNORM_BLOCK:
        return {MTL::PixelFormatASTC_12x10_LDR, 12, 10, 16};
    case VK_FORMAT_ASTC_12x10_SRGB_BLOCK:
        return {MTL::PixelFormatASTC_12x10_sRGB, 12, 10, 16};
    case VK_FORMAT_ASTC_12x10_SFLOAT_BLOCK:
        return {MTL::PixelFormatASTC_12x10_HDR, 12, 10, 16};
    case VK_FORMAT_ASTC_12x12_UNORM_BLOCK:
        return {MTL::PixelFormatASTC_12x12_LDR, 12, 12, 16};
    case VK_FORMAT_ASTC_12x12_SRGB_BLOCK:
        return {MTL::PixelFormatASTC_12x12_sRGB, 12, 12, 16};
    case VK_FORMAT_ASTC_12x12_SFLOAT_BLOCK:
        return {MTL::PixelFormatASTC_12x12_HDR, 12, 12, 16};
    default:
        return {};
    }
}

auto data::release(mtlctx& ctx) noexcept -> void {
    for (auto* view : storage_views)
        if (view && view != meta.texture) view->release();
    storage_views.clear();
    if (meta.texture) {
        ctx.remove(meta.texture);
        meta.texture->release();
        meta.texture = nullptr;
    }
}

auto pool::at(img::handle idx) const noexcept -> data* {
    if (idx.sampled != maxv<u16>) return sampled.slots[idx.sampled].get();
    if (idx.storage != maxv<u16>) return storage.slots[idx.storage].get();
    return nullptr;
}

auto init(mtlctx& ctx) noexcept -> void {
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
    if (!dead) abort("destroying invalid metal image: {}:{}", idx.sampled, idx.storage);
    auto span = u32(dead->storage_views.size());
    if (idx.sampled != maxv<u16>) ctx.sampled_ids[idx.sampled] = {};
    if (idx.storage != maxv<u16>)
        for (auto m = 0u; m < span; ++m) ctx.storage_ids[idx.storage + m] = {};
    dead->release(ctx);
    dead.reset();
    if (idx.sampled != maxv<u16>) p.sampled.bits.put(idx.sampled);
    if (idx.storage != maxv<u16>) p.storage.bits.put(idx.storage, span);
    idx = {};
}

auto update(img::handle& idx, uv3 extent, u32 dims, u32 usage, VkFormat fmt, recorder& r) noexcept -> void {
    auto ap = mtl::autorelease{};
    auto& ctx = *context::instance().impl;
    auto fd = format(fmt);
    if (fd.pixel == MTL::PixelFormatInvalid) abort("unsupported metal image format: {}", u32(fmt));

    auto w = std::max(1u, extent[0]);
    auto h = std::max(1u, extent[1]);
    auto d = dims == 3 ? std::max(1u, extent[2]) : 1u;
    auto mips = dims == 2 ? (extent[2] == 0 ? u32(std::bit_width(std::max(w, h))) : extent[2]) : 1u;
    auto tex_type = dims == 3 ? MTL::TextureType3D : MTL::TextureType2D;

    auto mtl_usage = MTL::TextureUsage{0};
    if (usage & 1u) mtl_usage |= MTL::TextureUsageShaderRead;
    if (usage & 2u) mtl_usage |= MTL::TextureUsageShaderRead | MTL::TextureUsageShaderWrite;

    auto* td = MTL::TextureDescriptor::alloc()->init();
    td->setTextureType(tex_type);
    td->setPixelFormat(fd.pixel);
    td->setWidth(w);
    td->setHeight(h);
    td->setDepth(d);
    td->setMipmapLevelCount(mips);
    td->setStorageMode(MTL::StorageModePrivate);
    td->setUsage(mtl_usage);
    auto* tex = mtl::check(ctx.device->newTexture(td), "metal texture");
    td->release();
    ctx.add(tex);

    auto storage_views = std::vector<MTL::Texture*>{};
    if (usage & 2u) {
        storage_views.reserve(mips);
        if (mips == 1u) {
            storage_views.push_back(tex);
        } else {
            for (auto m = 0u; m < mips; ++m) {
                auto view = tex->newTextureView(fd.pixel, tex_type, NS::Range::Make(m, 1), NS::Range::Make(0, 1));
                storage_views.push_back(mtl::check(view, "metal texture mip view"));
            }
        }
    }

    auto next = std::make_unique<data>();
    next->meta = {
        .texture = tex,
        .extent = {w, h, d},
        .mips = mips,
        .dims = dims,
        .format = fmt,
    };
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
        if (!old) abort("updating invalid metal image: {}:{}", idx.sampled, idx.storage);
        if (idx.storage != maxv<u16> && u32(old->storage_views.size()) != mips) {
            old_wi = idx.storage;
            idx.storage = u16(p.storage.bits.take(mips));
        }
    } else {
        old = std::move(p.storage.slots[idx.storage]);
        if (!old) abort("updating invalid metal image: {}:{}", idx.sampled, idx.storage);
        if (u32(old->storage_views.size()) != mips) {
            old_wi = idx.storage;
            idx.storage = u16(p.storage.bits.take(mips));
        }
        p.storage.slots[idx.storage] = std::move(next);
    }

    if (usage & 1u) ctx.sampled_ids[idx.sampled] = tex->gpuResourceID();
    if (!raw->storage_views.empty())
        for (auto m = 0u; m < u32(raw->storage_views.size()); ++m)
            ctx.storage_ids[idx.storage + m] = raw->storage_views[m]->gpuResourceID();

    if (old) {
        auto old_span = u32(old->storage_views.size());
        mtlcmd::retain(r, [old = std::move(old), old_wi, old_span]() mutable noexcept {
            auto& c = *context::instance().impl;
            old->release(c);
            old.reset();
            if (old_wi != maxv<u16>) {
                for (auto m = 0u; m < old_span; ++m) c.storage_ids[old_wi + m] = {};
                c.images->storage.bits.put(old_wi, old_span);
            }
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
    if (!e) abort("invalid metal image index: {}:{}", idx.sampled, idx.storage);
    return e->meta;
}

auto clear(mtlctx& ctx) noexcept -> void {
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
    auto fd = mtlimg::format(fmt);
    if (fd.pixel == MTL::PixelFormatInvalid) return false;
    if (mtlimg::bc(fmt)) return ctx.device->supportsBCTextureCompression();
    if (mtlimg::astc_hdr(fmt)) return ctx.device->supportsFamily(MTL::GPUFamilyApple6);
    if (mtlimg::astc_or_etc(fmt)) return ctx.device->supportsFamily(MTL::GPUFamilyApple2);
    return true;
}

}
