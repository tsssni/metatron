#include <metatron/render/texture/image.hpp>
#include <metatron/render/spectra/spectrum.hpp>
#include <metatron/core/infra/memory.hpp>
#include <metatron/core/infra/pipeline.hpp>
#include <metatron/core/infra/cmath.hpp>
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
        core::abort("unsupported ktx2 format {} in {}", u32(tex->vkFormat), path);
    }

    auto enc = core::memonc{r};
    for (auto m = 0u; m < tex->numLevels; ++m) {
        auto offset = usize{0};
        ktxTexture_GetImageOffset(ktxTexture(tex), m, 0, 0, &offset);
        auto sz = ktxTexture_GetImageSize(ktxTexture(tex), m) * core::max(1u, tex->baseDepth >> m);
        enc.copy(core::span{bufv<byte>{(byte*)tex->pData + offset}, sz}, dst, m);
    }

    r.retain(std::unique_ptr<ktxTexture2, auto (*)(ktxTexture2*)->void>(tex, [](ktxTexture2* p) { ktxTexture_Destroy(ktxTexture(p)); }));
}

}

Image_Vector_Texture::Image_Vector_Texture(Descriptor const& d, core::recorder& recorder) noexcept {
    texture = ft2{};
    load(recorder, d.path, texture);
    if (d.distribution == Image_Distribution::none) return;
    auto extent = this->texture.size();
    auto size = uzv2{std::bit_ceil(extent[0]), std::bit_ceil(extent[1])};
    auto weights = ftw2{};
    weights.update<core::ordinary<32>, core::encoding::sf>({size, 1});
    auto ctx = Context{this->texture, weights, d.distribution};
    core::pipenc{recorder, weight, ctx}.dispatch({uv2{size}, 1});
    distr.update(recorder, weights);
    recorder.retain(std::move(weights));
}

auto Image_Vector_Texture::operator()(fv2 const& uv, fv4 const& duvdxy) const noexcept -> fv4 {
    return texture[uv, duvdxy];
}

Image_Spectrum_Texture::Image_Spectrum_Texture(Descriptor const& d, core::recorder& recorder) noexcept
: color_space(d.color_space), type(d.type), image_tex({d.path, d.distribution, false}, recorder) {}

auto Image_Spectrum_Texture::operator()(fv2 const& uv, fv4 const& duvdxy, fv4 const& spec) const noexcept -> fv4 {
    auto rgba = image_tex(uv, duvdxy);
    auto rgb_spec = Rgb_Spectrum{rgba, type, color_space};
    return spec & rgb_spec;
}

auto Image_Spectrum_Texture::sample(core::Ray_Context const& ctx, fv2 const& u) const noexcept -> fv2 {
    return image_tex.distr.sample(u);
}

auto Image_Spectrum_Texture::pdf(fv2 const& uv) const noexcept -> f32 {
    return image_tex.distr.pdf(uv);
}

}
