#include <metatron/core/math/gaussian.hpp>
#include <metatron/render/filter/gaussian.hpp>
#include <vector>

namespace mttr::render {

Gaussian_Filter::Gaussian_Filter(Descriptor const& d, core::recorder& recorder) noexcept
: radius(d.radius), sigma(d.sigma) {
    auto constexpr extent = uv2{64u, 64u};
    auto weights = std::vector<f32>(core::prod(extent));
    for (auto y = 0u; y < extent[1]; ++y)
        for (auto x = 0u; x < extent[0]; ++x) {
            auto p = (fv2{f32(x), f32(y)} + 0.5f) / fv2{extent} * (2.f * radius) - radius;
            auto vx = core::gaussian(p[0], 0.f, sigma) - core::gaussian(radius[0], 0.f, sigma);
            auto vy = core::gaussian(p[1], 0.f, sigma) - core::gaussian(radius[1], 0.f, sigma);
            weights[y * extent[0] + x] = core::abs(vx * vy);
        }
    distr.update(recorder, weights, extent);
}

auto Gaussian_Filter::operator()(fv2 const& p) const noexcept -> f32 {
    auto vx = core::max(0.f, core::gaussian(p[0], 0.f, sigma) - core::gaussian(radius[0], 0.f, sigma));
    auto vy = core::max(0.f, core::gaussian(p[1], 0.f, sigma) - core::gaussian(radius[1], 0.f, sigma));
    return vx * vy;
}

auto Gaussian_Filter::sample(fv2 const& u) const noexcept -> Filter_Interaction {
    auto uv = distr.sample(u);
    auto p = uv * (2.f * radius) - radius;
    auto w = (*this)(p);
    auto pdf = distr.pdf(uv) / core::prod(2.f * radius);
    return {p, w, pdf};
}

}
