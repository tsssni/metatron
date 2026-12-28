#pragma once
#include <metatron/render/spectra/color-space.hpp>
#include <metatron/core/distribution/piecewise.hpp>
#include <metatron/core/math/ray.hpp>
#include <metatron/core/math/transform.hpp>
#include <string_view>

namespace mttr::render {

enum struct Image_Distribution {
    none,
    uniform,
    spherical,
};

struct Image_Vector_Texture final {
    struct Descriptor final {
        std::string_view path{};
        bool linear = true;
    };

    ft2 texture;

    Image_Vector_Texture(Descriptor const& d, core::recorder& recorder) noexcept;

    [[mttr::device]] auto operator()(fv2 const& uv, fv4 const& duvdxy) const noexcept -> fv4;
};

struct Image_Spectrum_Texture final {
    struct Descriptor final {
        std::string_view path{};
        Color_Space::Spectrum_Type type{};
        Image_Distribution distribution{};
        Color_Space const* color_space{};
    };

    Color_Space const* color_space;
    Color_Space::Spectrum_Type type;
    Image_Vector_Texture image;
    core::Piecewise_Distribution distr;

    Image_Spectrum_Texture(Descriptor const& d, core::recorder& recorder) noexcept;

    [[mttr::device]] auto operator()(fv2 const& uv, fv4 const& duvdxy, fv4 const& spec) const noexcept -> fv4;
    [[mttr::device]] auto sample(core::Ray_Context const& ctx, fv2 const& u) const noexcept -> fv2;
    [[mttr::device]] auto pdf(fv2 const& uv) const noexcept -> f32;
};

}
