#pragma once
#include <metatron/render/filter/filter.hpp>
#include <metatron/render/spectra/stochastic.hpp>
#include <metatron/core/infra/command.hpp>

namespace mttr::render {

struct Film;

struct Fixel final {
    Film* film;
    uv2 pixel;
    fv2 position;
    fv2 dxdy;
    f32 weight;

    [[mttr::device]] auto operator=(Stochastic_Spectrum const& spectrum) noexcept -> void;
};

struct Film final {
    struct Descriptor final {
        u32 spp = 16;
        u32 depth = 16;
        u32 stride = 1;
        u32 seed = 0;
        fv2 film_size{0.036f, 0.024f};
        uv2 image_size{1920, 1080};
        Visible_Spectrum const* r{};
        Visible_Spectrum const* g{};
        Visible_Spectrum const* b{};
        Color_Space const* color_space{};
    };

    u32 spp;
    u32 depth;
    u32 stride;
    u32 seed;
    fv2 film_size;
    uv2 image_size;

    Visible_Spectrum const* r;
    Visible_Spectrum const* g;
    Visible_Spectrum const* b;
    Color_Space const* color_space;

    twin<f32> image;
    fv2 dxdy;

    Film(Descriptor const& d, core::recorder& recorder) noexcept;

    [[mttr::device]] auto operator()(Filter filter, uv2 const& pixel, fv2 const& u) noexcept -> Fixel;
};

}
