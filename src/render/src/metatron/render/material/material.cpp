#include <metatron/render/material/interaction.hpp>

namespace mttr::render {

namespace {

auto bump(Constant_Vector_Texture const&, core::Ray_Context const&, Shape_Interaction const& intr, fv4 const&) noexcept -> fv3 {
    return intr.n;
}

auto bump(auto const& tex, core::Ray_Context const& ctx, Shape_Interaction const& intr, fv4 const& duvdxy) noexcept -> fv3 {
    auto du = 0.5f * (core::abs(duvdxy[0]) + core::abs(duvdxy[2]));
    if (du == 0.f) du = 0.0005f;
    auto dv = 0.5f * (core::abs(duvdxy[1]) + core::abs(duvdxy[3]));
    if (dv == 0.f) dv = 0.0005f;
    auto h = tex(intr.uv, duvdxy)[0];
    auto hu = tex(intr.uv + fv2{du, 0.f}, duvdxy)[0];
    auto hv = tex(intr.uv + fv2{0.f, dv}, duvdxy)[0];
    auto sign = ctx.inside ? -1.f : 1.f;
    auto dpdu = intr.dpdu + sign * ((hu - h) / du * intr.n + h * intr.dndu);
    auto dpdv = intr.dpdv + sign * ((hv - h) / dv * intr.n + h * intr.dndv);
    auto n = core::normalize<true>(core::cross(dpdu, dpdv));
    if (n == fv3{0.f}) return intr.n;
    return core::dot(n, intr.n) < 0.f ? -n : n;
}

}

auto emit(Spectrum_Texture emission, core::Ray_Context const& ctx, fv2 const& uv) noexcept -> fv4 {
    return emission ? emission(uv, {0.f}, ctx.lambda) : fv4{0.f};
}

auto perturb(Vector_Texture bump, Vector_Texture normal, core::Ray_Context const& ctx, Shape_Interaction const& intr, fv4 const& duvdxy) noexcept -> fv3 {
    if (bump) return bump.visit([&](auto* p) noexcept { return render::bump(*p, ctx, intr, duvdxy); });
    if (normal) {
        auto tbn = core::transpose(fm33{intr.tn, intr.bn, intr.n});
        auto n = core::normalize<true>((core::shrink(normal(intr.uv, duvdxy)) * 2.f - 1.f) | tbn);
        if (n == fv3{0.f}) return intr.n;
        return n;
    }
    return intr.n;
}

}
