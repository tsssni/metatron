#pragma once
#include <metatron/render/spectra/spectrum.hpp>
#include <metatron/core/infra/vector.hpp>

namespace mttr::render {

struct Stochastic_Spectrum final {
    fv4 lambda = {};
    fv4 value = {};
    [[mttr::device]] Stochastic_Spectrum(fv4 const& lambda, fv4 const& value) noexcept;
    [[mttr::device]] Stochastic_Spectrum(f32 u, f32 v = 0.f) noexcept;
    [[mttr::device]] auto operator()(Spectrum spectrum) const noexcept -> f32;
};

}
