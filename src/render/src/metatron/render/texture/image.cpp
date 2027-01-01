#include <metatron/render/texture/image.hpp>
#include <metatron/render/spectra/spectrum.hpp>
#include <metatron/core/infra/cmath.hpp>
#include <metatron/core/infra/memory.hpp>
#include <metatron/core/stl/filesystem.hpp>
#include <metatron/core/stl/print.hpp>
#include <ktx.h>
#include <cstring>

namespace mttr::render {

namespace {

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
    auto total = ktxTexture_GetDataSize(ktxTexture(tex));
    auto stage = hsb<byte>{total};
    std::memcpy(stage.ptr, tex->pData, total);
    auto enc = core::memonc{r};
    for (auto m = 0u; m < tex->numLevels; ++m) {
        auto offset = usize{0};
        ktxTexture_GetImageOffset(ktxTexture(tex), m, 0, 0, &offset);
        auto sz = ktxTexture_GetImageSize(ktxTexture(tex), m) * core::max(1u, tex->baseDepth >> m);
        enc.copy(core::span{hsbv<byte>{stage.ptr + offset}, sz}, dst, m);
    }
    r.retain(std::move(stage));
    ktxTexture_Destroy(ktxTexture(tex));
}

}

Image_Vector_Texture::Image_Vector_Texture(ft2 texture) noexcept
: texture(std::move(texture)) {}

Image_Vector_Texture::Image_Vector_Texture(Descriptor const& d, core::recorder& recorder) noexcept {
    texture = ft2{};
    load(recorder, d.path, texture);
}

auto Image_Vector_Texture::operator()(fv2 const& uv, fv4 const& duvdxy) const noexcept -> fv4 {
    return texture[uv, duvdxy];
}

Image_Spectrum_Texture::Image_Spectrum_Texture(
    ft2 texture,
    Color_Space::Spectrum_Type type,
    Color_Space const* color_space
) noexcept
: color_space(color_space), type(type), image(std::move(texture)) {}

Image_Spectrum_Texture::Image_Spectrum_Texture(Descriptor const& d, core::recorder& recorder) noexcept
: Image_Spectrum_Texture(
      Image_Vector_Texture{{d.path, false}, recorder}.texture,
      d.type, d.color_space
  ) {}

auto Image_Spectrum_Texture::operator()(fv2 const& uv, fv4 const& duvdxy, fv4 const& spec) const noexcept -> fv4 {
    auto rgba = image(uv, duvdxy);
    auto rgb_spec = Rgb_Spectrum{rgba, type, color_space};
    return spec & rgb_spec;
}

}
