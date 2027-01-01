#include <metatron/render/media/rayleigh.hpp>
#include <metatron/core/math/sphere.hpp>

namespace mttr::render {

auto Rayleigh_Phase_Function::operator()(fv3 const& wo, fv3 const& wi) const noexcept -> Phase_Interaction {
    auto cos_theta = core::dot(-wo, wi);
    auto f = (3.f / (16.f * core::pi)) * (1.f + cos_theta * cos_theta);
    return {fv4{f}, wi, f};
}

auto Rayleigh_Phase_Function::sample(
    core::Ray_Context const& ctx, fv2 const& u
) const noexcept -> Phase_Interaction {
    auto q = 4.f * u[0] - 2.f;
    auto a = core::abs(q);
    auto w = core::cbrt(a + core::sqrt(a * a + 1.f));
    auto cos_theta = core::clamp((q < 0.f ? -1.f : 1.f) * (w - 1.f / w), -1.f, 1.f);
    auto wi = core::unit_spherical_to_cartesian(cos_theta, 2.f * core::pi * u[1]);
    return (*this)({0.f, -1.f, 0.f}, wi);
}

}
