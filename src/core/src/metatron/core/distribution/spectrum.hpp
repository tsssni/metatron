#pragma once
#include <metatron/core/infra/arithmetic.hpp>
#include <metatron/core/infra/cmath.hpp>

namespace mttr::core {

struct Spectrum_Distribution final {
    auto constexpr sample(f32 u) const noexcept -> f32;
    auto constexpr pdf(f32 x) const noexcept -> f32;
};

auto constexpr Spectrum_Distribution::sample(f32 u) const noexcept -> f32 {
    return 538.f - 138.888889f * atanh(0.85691062f - 1.82750197f * u);
}

auto constexpr Spectrum_Distribution::pdf(f32 x) const noexcept -> f32 {
    if (x < 360.f || x > 830.f) return 0.f;
    return 0.0039398042f / pow<2>(cosh(0.0072f * (x - 538.f)));
}

}
