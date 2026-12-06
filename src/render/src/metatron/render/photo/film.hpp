#pragma once
#include <metatron/render/filter/filter.hpp>
#include <metatron/render/spectra/stochastic.hpp>
#include <metatron/scene/resource.hpp>

namespace mtt::render {

struct Film;

struct Fixel final {
    Film* film;
    uzv2 pixel;
    fv2 position;
    fv2 dxdy;
    f32 weight;

    auto operator=(Stochastic_Spectrum const& spectrum) noexcept -> void;
};

struct [[mtt::reflection]] Film final {
    u32 spp;
    u32 depth;
    u32 stride;
    fv2 film_size;
    uv2 image_size;

    Spectrum r;
    Spectrum g;
    Spectrum b;
    Color_Space const* color_space;

    dvb<f32> image;
    fv2 dxdy;

    Film(
        u32 spp = 16,
        u32 depth = 16,
        u32 stride = 1,
        fv2 film_size = {0.036f, 0.024f},
        uv2 image_size = {1920, 1080},
        Spectrum r = scene::ref<Spectrum, "/spectra/CIE-X">,
        Spectrum g = scene::ref<Spectrum, "/spectra/CIE-Y">,
        Spectrum b = scene::ref<Spectrum, "/spectra/CIE-Z">,
        Color_Space const* color_space = scene::ref<Color_Space const*, "/color-space/sRGB">
    ) noexcept;

    auto operator()(
        Filter filter,
        uzv2 const& pixel,
        fv2 const& u
    ) noexcept -> Fixel;
};

}
