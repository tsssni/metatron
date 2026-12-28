#pragma once
#include <metatron/core/infra/type.hpp>
#include <array>

namespace mttr::core {

template<usize n>
struct Discrete_Distribution final {
    std::array<f32, n> pdf{0.f};
    std::array<f32, n + 1> cdf{0.f};
    auto constexpr update(std::array<f32, n> const& ws) noexcept -> void;
    auto constexpr sample(f32 u) const noexcept -> usize;
};

template<usize n>
auto constexpr Discrete_Distribution<n>::update(std::array<f32, n> const& ws) noexcept -> void {
    pdf = ws;
    cdf[0] = 0.f;
    for (auto i = 1uz; i <= n; ++i)
        cdf[i] = cdf[i - 1] + pdf[i - 1];
}

template<usize n>
auto constexpr Discrete_Distribution<n>::sample(f32 u) const noexcept -> usize {
    auto i = 0uz;
    for (; i + 1 < pdf.size() && u >= cdf[i + 1] && cdf[i + 1] < cdf[n]; ++i);
    return i;
}

}
