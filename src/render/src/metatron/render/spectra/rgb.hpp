#pragma once
#include <metatron/render/spectra/color-space.hpp>

namespace mttr::render {

// method: https://jo.dreggn.org/home/2019_wide_gamut.pdf
// polynomial fits data: https://github.com/mitsuba-renderer/mitsuba3/tree/master/ext/rgb2spec
struct Rgb_Spectrum final {
    struct Descriptor final {
        fv3 rgb{};
        Color_Space::Spectrum_Type type{};
        Color_Space const* color_space{};
    };

    fv3 c;
    f32 s;
    Discrete_Spectrum* illuminant;

    Rgb_Spectrum(Descriptor const& d) noexcept;
    [[mttr::device]] Rgb_Spectrum(fv3 const& rgb, Color_Space::Spectrum_Type type, Color_Space const* cs) noexcept;
    [[mttr::device]] auto operator()(fv4 const& lambda) const noexcept -> fv4;
};

}
