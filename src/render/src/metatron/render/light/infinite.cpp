#include <metatron/render/light/infinite.hpp>
#include <metatron/core/distribution/sphere.hpp>
#include <metatron/core/math/sphere.hpp>

namespace mttr::render {

auto Infinite_Light::operator()(core::Ray const& r, fv4 const& lambda) const noexcept -> Light_Interaction {
    auto uv = core::cartesian_to_equal_area(core::normalize(r.d));
    return {
        .L = emission(uv, {}, lambda),
        .wi = r.d,
        .p = r.o + r.d * 65504.f,
        .t = 65504.f,
        .pdf = core::Sphere_Distribution{}.pdf(),
    };
}

auto Infinite_Light::sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Light_Interaction {
    auto wi = core::Sphere_Distribution{}.sample({u[0], u[1]});
    return (*this)({ctx.r.o, wi}, ctx.lambda);
}

}
