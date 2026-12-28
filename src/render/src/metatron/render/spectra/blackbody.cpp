#include <metatron/render/spectra/blackbody.hpp>
#include <metatron/render/spectra/interaction.hpp>
#include <metatron/core/infra/arithmetic.hpp>

namespace mttr::render {

auto Blackbody_Spectrum::operator()(f32 lambda) const noexcept -> f32 {
    if (T <= 0.f) return 0.f;

    auto constexpr c = 299792458.f;
    auto constexpr h = 6.62606957e-34f;
    auto constexpr kb = 1.3806488e-23f;

    auto l = lambda * 1e-9f;
    auto exponent = (h * c) / (l * kb * T);
    if (exponent > 88.f) return 0.f;
    auto L = (2.f * h * c * c) / (core::pow<5>(l) * (core::exp(exponent) - 1.f));
    return core::isvalid(L) ? L * 1e-9f / CIE_Y_integral : 0.f;
}

}
