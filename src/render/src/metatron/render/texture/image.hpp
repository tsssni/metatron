#pragma once
#include <metatron/render/spectra/color-space.hpp>
#include <metatron/scene/resource.hpp>
#include <metatron/core/distribution/piecewise.hpp>
#include <metatron/core/math/ray.hpp>
#include <metatron/core/math/transform.hpp>
#include <string_view>

namespace mtt::render {

enum struct Image_Distribution {
    none,
    uniform,
    spherical,
};

struct [[mtt::reflection]] Image_Vector_Texture final {
    ft2 texture;
    core::Piecewise_Distribution distr;

    Image_Vector_Texture(
        std::string_view path,
        Image_Distribution distribution = Image_Distribution::none,
        bool linear = true,
        core::recorder& recorder = scene::ext<core::recorder&>
    ) noexcept;

    auto operator()(
        fv2 const& uv, fv4 const& duvdxy
    ) const noexcept -> fv4;
    auto sample(
        core::Ray_Context const& ctx, fv2 const& u
    ) const noexcept -> fv2;
    auto pdf(fv2 const& uv) const noexcept -> f32;
};

struct [[mtt::reflection]] Image_Spectrum_Texture final {
    Color_Space const* color_space;
    Color_Space::Spectrum_Type type;
    Image_Vector_Texture image_tex;

    Image_Spectrum_Texture(
        std::string_view path,
        Color_Space::Spectrum_Type type,
        Image_Distribution distribution,
        Color_Space const* color_space = scene::ref<Color_Space const*, "/color-space/sRGB">,
        core::recorder& recorder = scene::ext<core::recorder&>
    ) noexcept;

    auto operator()(
        fv2 const& uv, fv4 const& duvdxy, fv4 const& spec
    ) const noexcept -> fv4;
    auto sample(
        core::Ray_Context const& ctx, fv2 const& u
    ) const noexcept -> fv2;
    auto pdf(fv2 const& uv) const noexcept -> f32;
};

}
