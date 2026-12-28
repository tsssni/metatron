#include <metatron/render/light/volume.hpp>

namespace mttr::render {

auto Volume_Light::operator()(core::Ray const& r, fv4 const& lambda) const noexcept -> Light_Interaction {
    // could only be hit by medium marching
    return {};
}

auto Volume_Light::sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Light_Interaction {
    auto m_intr = medium->sample(ctx, u, primitive);
    if (m_intr.t < core::epsilon<f32>) return {};
    auto vol = core::prod(medium->power.voxel_size);
    return {
        .L = m_intr.sigma_a * m_intr.sigma_e,
        .sigma_maj = m_intr.sigma_maj,
        .wi = core::normalize(m_intr.p - ctx.r.o),
        .p = m_intr.p,
        .t = m_intr.t,
        .pdf = core::pow<2>(m_intr.t) / vol,
    };
}

}
