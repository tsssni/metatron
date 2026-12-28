#pragma once
#include <metatron/core/infra/arithmetic.hpp>
#include <metatron/core/infra/cmath.hpp>

namespace mttr::core {

struct Exponential_Distribution final {
    f32 a;
    auto constexpr sample(f32 u) const noexcept -> f32;
    auto constexpr pdf(f32 x) const noexcept -> f32;
};

auto constexpr Exponential_Distribution::sample(f32 u) const noexcept -> f32 {
    if (a < epsilon<f32>) return high<f32>;
    return -log(1.f - saturate<true>(u)) / a;
}

auto constexpr Exponential_Distribution::pdf(f32 x) const noexcept -> f32 {
    return a * exp(-a * x);
}

}
