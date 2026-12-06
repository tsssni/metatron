#pragma once
#include <metatron/render/spectra/color-space.hpp>
#include <metatron/scene/resource.hpp>

namespace mtt::render {

// method: https://jo.dreggn.org/home/2019_wide_gamut.pdf
// polynomial fits data: https://github.com/mitsuba-renderer/mitsuba3/tree/master/ext/rgb2spec
struct [[mtt::reflection]] Rgb_Spectrum final {
    fv3 c;
    f32 s;
    Discrete_Spectrum* illuminant;
    Rgb_Spectrum(
        fv3 rgb,
        Color_Space::Spectrum_Type type,
        Color_Space const* color_space = scene::ref<Color_Space const*, "/color-space/sRGB">
    ) noexcept;
    auto operator()(f32 lambda) const noexcept -> f32;
};

}
