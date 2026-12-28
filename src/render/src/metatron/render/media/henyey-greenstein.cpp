#include <metatron/render/media/henyey-greenstein.hpp>
#include <metatron/core/math/sphere.hpp>

namespace mttr::render {

auto Henyey_Greenstein_Phase_Function::operator()(fv3 const& wo, fv3 const& wi) const noexcept -> Phase_Interaction {
    if (core::abs(g) < 1e-3f) return {fv4{1.f / (4.f * core::pi)}, wi, 1.f / (4.f * core::pi)};
    auto f = core::guarded_div((1.f - g * g) / (4.f * core::pi), core::pow<3, 2, true>(1.f + g * g + 2.f * g * core::dot(-wo, wi)));
    return {fv4{f}, wi, f};
}

auto Henyey_Greenstein_Phase_Function::sample(
    core::Ray_Context const& ctx, fv2 const& u
) const noexcept -> Phase_Interaction {
    auto phi = 2.f * core::pi * u[1];
    if (core::abs(g) < 1e-3f) {
        auto wi = core::unit_spherical_to_cartesian(1.f - 2.f * u[0], phi);
        return {fv4{1.f / (4.f * core::pi)}, wi, 1.f / (4.f * core::pi)};
    }
    auto sqr_term = core::guarded_div(1.f - g * g, 1.f + g - 2.f * g * u[0]);
    auto cos_theta = core::clamp(-(1.f + g * g - core::pow<2>(sqr_term)) / (2.f * g), -1.f, 1.f);
    auto wi = core::unit_spherical_to_cartesian(cos_theta, phi);
    return (*this)({0.f, -1.f, 0.f}, wi);
}

}
