#pragma once
#include <metatron/render/spectra/visible.hpp>
#include <string>

namespace mttr::render {

struct Discrete_Spectrum final {
    struct Descriptor final {
        std::string path{};
    };

    Visible_Spectrum visible;

    Discrete_Spectrum(Descriptor const& d) noexcept;
    [[mttr::device]] auto operator()(f32 lambda) const noexcept -> f32;
};

}
