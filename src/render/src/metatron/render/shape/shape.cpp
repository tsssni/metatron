#include <metatron/render/shape/shape.hpp>

namespace mttr::render {

auto solid_angle_jacobian(core::Transform const& t, fv3 const& wl) noexcept -> f32 {
    auto det = core::abs(core::determinant(t.transform));
    auto w = fv3{core::expand(wl, 0.f) | t};
    return core::guarded_div(core::pow<3>(core::length(w)), det);
}

}
