#include <metatron/render/texture/image.hpp>
#include <metatron/render/spectra/spectrum.hpp>
#include <metatron/core/math/cmath.hpp>
#include <metatron/core/stl/filesystem.hpp>
#include <metatron/core/stl/print.hpp>
#include <ktx.h>
#include <vulkan/vulkan_core.h>
#include <bit>
#include <memory>

namespace mtt::render {

namespace {

struct Context final {
    ft2v texture;
    ftw2v weights;
    Image_Distribution distribution;
};

[[mtt::kernel]] auto weight(Context& ctx, core::invocation ivc) noexcept -> void {
    auto px = ivc.global;
    auto uv = (fv2{px} + 0.5f) / fv2{ctx.weights.size()};
    auto c = ctx.texture[fv3{uv, 0.f}];
    auto w = core::abs(core::avg(core::shrink(c)));
    if (ctx.distribution == Image_Distribution::spherical) w *= core::sin(uv[1] * core::pi);
    ctx.weights[uzv3{px}] = fv4{w, 0.f, 0.f, 0.f};
}

auto load(core::recorder& r, std::string_view path, ft2& dst) noexcept -> void {
    auto abs = core::filesystem::find(path);
    auto* tex = (ktxTexture2*)nullptr;
    auto err = ktxTexture2_CreateFromNamedFile(abs.c_str(), KTX_TEXTURE_CREATE_LOAD_IMAGE_DATA_BIT, &tex);
    if (err != KTX_SUCCESS || !tex) core::abort("cannot open ktx2 image {}", path);

    auto extent = uzv3{tex->baseWidth, tex->baseHeight, tex->numLevels};
    auto init = [&]<typename S, core::encoding E>() {
        if constexpr (requires { dst.template update<S, E>(extent); }) dst.template update<S, E>(extent);
    };
    switch (tex->vkFormat) {
    case VK_FORMAT_R8_UNORM:
        init.template operator()<core::ordinary<8>, core::encoding::un>();
        break;
    case VK_FORMAT_R8_SRGB:
        init.template operator()<core::ordinary<8>, core::encoding::srgb>();
        break;
    case VK_FORMAT_R8G8_UNORM:
        init.template operator()<core::ordinary<8, 8>, core::encoding::un>();
        break;
    case VK_FORMAT_R8G8B8A8_UNORM:
        init.template operator()<core::ordinary<8, 8, 8, 8>, core::encoding::un>();
        break;
    case VK_FORMAT_R8G8B8A8_SRGB:
        init.template operator()<core::ordinary<8, 8, 8, 8>, core::encoding::srgb>();
        break;
    case VK_FORMAT_R16G16B16A16_SFLOAT:
        init.template operator()<core::ordinary<16, 16, 16, 16>, core::encoding::sf>();
        break;
    case VK_FORMAT_R32_SFLOAT:
        init.template operator()<core::ordinary<32>, core::encoding::sf>();
        break;
    case VK_FORMAT_R32G32B32A32_SFLOAT:
        init.template operator()<core::ordinary<32, 32, 32, 32>, core::encoding::sf>();
        break;
    case VK_FORMAT_BC1_RGB_UNORM_BLOCK:
    case VK_FORMAT_BC1_RGBA_UNORM_BLOCK:
        init.template operator()<core::bc<1>, core::encoding::un>();
        break;
    case VK_FORMAT_BC1_RGB_SRGB_BLOCK:
    case VK_FORMAT_BC1_RGBA_SRGB_BLOCK:
        init.template operator()<core::bc<1>, core::encoding::srgb>();
        break;
    case VK_FORMAT_BC2_UNORM_BLOCK:
        init.template operator()<core::bc<2>, core::encoding::un>();
        break;
    case VK_FORMAT_BC2_SRGB_BLOCK:
        init.template operator()<core::bc<2>, core::encoding::srgb>();
        break;
    case VK_FORMAT_BC3_UNORM_BLOCK:
        init.template operator()<core::bc<3>, core::encoding::un>();
        break;
    case VK_FORMAT_BC3_SRGB_BLOCK:
        init.template operator()<core::bc<3>, core::encoding::srgb>();
        break;
    case VK_FORMAT_BC4_UNORM_BLOCK:
        init.template operator()<core::bc<4>, core::encoding::un>();
        break;
    case VK_FORMAT_BC4_SNORM_BLOCK:
        init.template operator()<core::bc<4>, core::encoding::sn>();
        break;
    case VK_FORMAT_BC5_UNORM_BLOCK:
        init.template operator()<core::bc<5>, core::encoding::un>();
        break;
    case VK_FORMAT_BC5_SNORM_BLOCK:
        init.template operator()<core::bc<5>, core::encoding::sn>();
        break;
    case VK_FORMAT_BC6H_UFLOAT_BLOCK:
        init.template operator()<core::bc<6>, core::encoding::uf>();
        break;
    case VK_FORMAT_BC6H_SFLOAT_BLOCK:
        init.template operator()<core::bc<6>, core::encoding::sf>();
        break;
    case VK_FORMAT_BC7_UNORM_BLOCK:
        init.template operator()<core::bc<7>, core::encoding::un>();
        break;
    case VK_FORMAT_BC7_SRGB_BLOCK:
        init.template operator()<core::bc<7>, core::encoding::srgb>();
        break;
    case VK_FORMAT_ASTC_4x4_UNORM_BLOCK:
        init.template operator()<core::astc<4, 4>, core::encoding::ldr>();
        break;
    case VK_FORMAT_ASTC_4x4_SRGB_BLOCK:
        init.template operator()<core::astc<4, 4>, core::encoding::srgb>();
        break;
    case VK_FORMAT_ASTC_4x4_SFLOAT_BLOCK:
        init.template operator()<core::astc<4, 4>, core::encoding::hdr>();
        break;
    case VK_FORMAT_ASTC_6x6_UNORM_BLOCK:
        init.template operator()<core::astc<6, 6>, core::encoding::ldr>();
        break;
    case VK_FORMAT_ASTC_6x6_SRGB_BLOCK:
        init.template operator()<core::astc<6, 6>, core::encoding::srgb>();
        break;
    case VK_FORMAT_ASTC_6x6_SFLOAT_BLOCK:
        init.template operator()<core::astc<6, 6>, core::encoding::hdr>();
        break;
    case VK_FORMAT_ASTC_8x8_UNORM_BLOCK:
        init.template operator()<core::astc<8, 8>, core::encoding::ldr>();
        break;
    case VK_FORMAT_ASTC_8x8_SRGB_BLOCK:
        init.template operator()<core::astc<8, 8>, core::encoding::srgb>();
        break;
    case VK_FORMAT_ASTC_8x8_SFLOAT_BLOCK:
        init.template operator()<core::astc<8, 8>, core::encoding::hdr>();
        break;
    default:
        break;
    }

    auto enc = core::memonc{r};
    for (auto m = 0u; m < tex->numLevels; ++m) {
        auto offset = usize{0};
        ktxTexture_GetImageOffset(ktxTexture(tex), m, 0, 0, &offset);
        auto sz = ktxTexture_GetImageSize(ktxTexture(tex), m) * core::max(1u, tex->baseDepth >> m);
        enc.copy(core::span<byte>{bufv<byte>{(byte*)tex->pData + offset}, sz}, dst, m);
    }
    r.retain(std::unique_ptr<ktxTexture2, auto (*)(ktxTexture2*)->void>(tex, [](ktxTexture2* p) { ktxTexture_Destroy(ktxTexture(p)); }));
}

}

Image_Vector_Texture::Image_Vector_Texture(
    std::string_view path, Image_Distribution distribution, bool linear, core::recorder& recorder
) noexcept {
    texture = ft2{};
    load(recorder, path, texture);
    if (distribution == Image_Distribution::none) return;
    auto extent = this->texture.size();
    auto size = uzv2{std::bit_ceil(extent[0]), std::bit_ceil(extent[1])};
    auto weights = ftw2{};
    weights.update<core::ordinary<32>, core::encoding::sf>({size, 1});
    auto ctx = Context{this->texture, weights, distribution};
    core::pipenc{recorder, weight, ctx}.dispatch({uv2{size}, 1});
    distr.update(recorder, weights);
    recorder.retain(std::move(weights));
}

auto Image_Vector_Texture::operator()(
    fv2 const& uv, fv4 const& duvdxy
) const noexcept -> fv4 {
    return texture[uv, duvdxy];
}

auto Image_Vector_Texture::sample(
    core::Ray_Context const& ctx, fv2 const& u
) const noexcept -> fv2 {
    return distr.sample(u);
}

auto Image_Vector_Texture::pdf(fv2 const& uv) const noexcept -> f32 {
    return distr.pdf(uv);
}

Image_Spectrum_Texture::Image_Spectrum_Texture(
    std::string_view path,
    Color_Space::Spectrum_Type type,
    Image_Distribution distribution,
    Color_Space const* color_space,
    core::recorder& recorder
) noexcept
: color_space(color_space), type(type), image_tex(path, distribution, false, recorder) {}

auto Image_Spectrum_Texture::operator()(fv2 const& uv, fv4 const& duvdxy, fv4 const& spec) const noexcept -> fv4 {
    auto rgba = image_tex(uv, duvdxy);
    auto rgb_spec = Rgb_Spectrum{
        rgba,
        type,
        color_space,
    };
    return spec & rgb_spec;
}

auto Image_Spectrum_Texture::sample(
    core::Ray_Context const& ctx, fv2 const& u
) const noexcept -> fv2 {
    return image_tex.sample(ctx, u);
}

auto Image_Spectrum_Texture::pdf(fv2 const& uv) const noexcept -> f32 {
    return image_tex.pdf(uv);
}

}
