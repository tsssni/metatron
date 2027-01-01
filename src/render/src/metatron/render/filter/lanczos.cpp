#include <metatron/render/filter/lanczos.hpp>
#include <metatron/core/math/trigonometric.hpp>
#include <vector>

namespace mttr::render {

Lanczos_Filter::Lanczos_Filter(Descriptor const& d, core::recorder& recorder) noexcept
: radius(d.radius), tau(d.tau) {
    auto constexpr extent = uv2{64u, 64u};
    auto weights = std::vector<f32>(core::prod(extent));
    for (auto y = 0u; y < extent[1]; ++y)
        for (auto x = 0u; x < extent[0]; ++x) {
            auto p = (fv2{f32(x), f32(y)} + 0.5f) / fv2{extent} * (2.f * radius) - radius;
            auto w = core::windowed_sinc(p[0], tau) * core::windowed_sinc(p[1], tau);
            weights[y * extent[0] + x] = core::abs(w);
        }
    distr.update(recorder, weights, extent);
}

auto Lanczos_Filter::operator()(fv2 const& p) const noexcept -> f32 {
    return prod(foreach([&](f32 x, usize i) -> f32 { return core::abs(x) > radius[i] ? 0.f : core::windowed_sinc(x, tau); }, p));
}

auto Lanczos_Filter::sample(fv2 const& u) const noexcept -> Filter_Interaction {
    auto uv = distr.sample(u);
    auto p = uv * (2.f * radius) - radius;
    auto w = (*this)(p);
    auto pdf = distr.pdf(uv) / core::prod(2.f * radius);
    return {p, w, pdf};
}

}
