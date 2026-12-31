#pragma once
#include <metatron/render/spectra/color-space.hpp>
#include <metatron/core/infra/image.hpp>
#include <metatron/core/math/ray.hpp>
#include <metatron/core/math/transform.hpp>
#include <string_view>

namespace mttr::render {

struct Image_Vector_Texture final {
    struct Descriptor final {
        std::string_view path{};
        bool linear = true;
    };

    ft2 texture;

    Image_Vector_Texture() noexcept = default;
    Image_Vector_Texture(ft2 texture) noexcept;
    Image_Vector_Texture(Descriptor const& d, core::recorder& recorder) noexcept;

    [[mttr::device]] auto operator()(fv2 const& uv, fv4 const& duvdxy) const noexcept -> fv4;
};

struct Image_Spectrum_Texture final {
    struct Descriptor final {
        std::string_view path{};
        Color_Space::Spectrum_Type type{};
        Color_Space const* color_space{};
    };

    Color_Space const* color_space{};
    Color_Space::Spectrum_Type type{};
    Image_Vector_Texture image{};

    Image_Spectrum_Texture() noexcept = default;
    Image_Spectrum_Texture(
        ft2 texture,
        Color_Space::Spectrum_Type type,
        Color_Space const* color_space
    ) noexcept;
    Image_Spectrum_Texture(Descriptor const& d, core::recorder& recorder) noexcept;

    [[mttr::device]] auto operator()(fv2 const& uv, fv4 const& duvdxy, fv4 const& spec) const noexcept -> fv4;
};

}
