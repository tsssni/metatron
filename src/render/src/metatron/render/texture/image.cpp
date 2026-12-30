#include <metatron/render/texture/image.hpp>
#include <metatron/render/spectra/spectrum.hpp>
#include <metatron/core/infra/cmath.hpp>
#include <metatron/core/infra/memory.hpp>
#include <metatron/core/infra/pipeline.hpp>
#include <metatron/core/stl/filesystem.hpp>
#include <metatron/core/stl/print.hpp>
#include <ktx.h>
#include <bit>
#include <memory>

namespace mttr::render {

namespace {

struct Context final {
    ft2v texture;
    ftw2v weights;
    Image_Distribution distribution;
};

[[mttr::kernel]] auto weight(Context& ctx, uv2 px, uv2) noexcept -> void {
    auto uv = (fv2{px} + 0.5f) / fv2{ctx.weights.size()};
    auto c = ctx.texture[fv3{uv, 0.f}];
    auto w = core::abs(core::avg(core::shrink(c)));
    if (ctx.distribution == Image_Distribution::spherical) w *= core::sin(uv[1] * core::pi);
    ctx.weights[uv3{px, 0}] = fv4{w, 0.f, 0.f, 0.f};
}

auto load(core::recorder& r, std::string_view path, ft2& dst) noexcept -> void {
    auto abs = core::filesystem::find(path);
    auto* tex = (ktxTexture2*)nullptr;
    auto err = ktxTexture2_CreateFromNamedFile(abs.c_str(), KTX_TEXTURE_CREATE_LOAD_IMAGE_DATA_BIT, &tex);
    if (err != KTX_SUCCESS || !tex) core::abort("cannot open ktx2 image {}", path);

    if (ktxTexture2_IsTranscodable(tex)) {
        auto target = KTX_TTF_NOSELECTION;
        if (ktxTexture2_IsHDR(tex)) {
            auto model = ktxTexture2_GetColorModel_e(tex);
            if (model == KHR_DF_MODEL_UASTC_HDR_6x6 && core::img::support(VK_FORMAT_ASTC_6x6_SFLOAT_BLOCK))
                target = KTX_TTF_ASTC_HDR_6x6_RGBA;
            else if (core::img::support(VK_FORMAT_ASTC_4x4_SFLOAT_BLOCK))
                target = KTX_TTF_ASTC_HDR_4x4_RGBA;
            else if (core::img::support(VK_FORMAT_BC6H_UFLOAT_BLOCK))
                target = KTX_TTF_BC6HU_RGB;
            else
                target = KTX_TTF_RGBA_HALF;
        } else {
            if (core::img::support(VK_FORMAT_ASTC_4x4_UNORM_BLOCK))
                target = KTX_TTF_ASTC_LDR_4x4_RGBA;
            else if (core::img::support(VK_FORMAT_BC7_UNORM_BLOCK))
                target = KTX_TTF_BC7_RGBA;
            else
                target = KTX_TTF_RGBA32;
        }
        err = ktxTexture2_TranscodeBasis(tex, target, 0);
        if (err != KTX_SUCCESS) core::abort("cannot transcode ktx2 image {}: {}", path, ktxErrorString(err));
    }

    if (!core::img::support(VkFormat(tex->vkFormat)))
        core::abort("unsupported ktx2 format {} in {}", u32(tex->vkFormat), path);
    dst.update(VkFormat(tex->vkFormat), uv3{tex->baseWidth, tex->baseHeight, tex->numLevels}, r);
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
}

auto Image_Vector_Texture::operator()(fv2 const& uv, fv4 const& duvdxy) const noexcept -> fv4 {
    return texture[uv, duvdxy];
}

Image_Spectrum_Texture::Image_Spectrum_Texture(Descriptor const& d, core::recorder& recorder) noexcept
: color_space(d.color_space), type(d.type), image({d.path, false}, recorder) {
    if (d.distribution == Image_Distribution::none) return;
    auto extent = image.texture.size();
    auto size = uv2{std::bit_ceil(extent[0]), std::bit_ceil(extent[1])};
    auto weights = ftw2{};
    weights.update(VK_FORMAT_R32_SFLOAT, {size, 1}, recorder);
    auto ctx = Context{image.texture, weights, d.distribution};
    core::pipenc{recorder}.dispatch<weight>(ctx, size);
    distr.update(recorder, weights);
    recorder.retain(std::move(weights));
}

auto Image_Spectrum_Texture::operator()(fv2 const& uv, fv4 const& duvdxy, fv4 const& spec) const noexcept -> fv4 {
    auto rgba = image(uv, duvdxy);
    auto rgb_spec = Rgb_Spectrum{rgba, type, color_space};
    return spec & rgb_spec;
}

auto Image_Spectrum_Texture::sample(core::Ray_Context const& ctx, fv2 const& u) const noexcept -> fv2 {
    return distr.sample(u);
}

auto Image_Spectrum_Texture::pdf(fv2 const& uv) const noexcept -> f32 {
    return distr.pdf(uv);
}

}
