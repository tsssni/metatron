#pragma once
#include <metatron/render/shape/interaction.hpp>
#include <metatron/render/texture/texture.hpp>
#include <metatron/core/math/ray.hpp>
#include <metatron/core/math/transform.hpp>
#include <metatron/core/stl/concept.hpp>
#include <metatron/core/stl/enum.hpp>

namespace mttr::render {

enum struct Bsdf_Flags {
    specular = 1 << 0,
    interface = 1 << 1,
    degraded = 1 << 2,
    transmissive = 1 << 3,
};

struct Bsdf_Interaction final {
    fv4 f;
    fv4 eta;
    fv3 wi;
    f32 pdf;
    Bsdf_Flags flags{};
};

template<typename T>
concept Scattering = requires(
    T const& t,
    fv3 const& wo, fv3 const& wi,
    core::Ray_Context const& ctx, fv3 const& u
) {
    { t(wo, wi) } noexcept -> std::same_as<Bsdf_Interaction>;
    { t.sample(ctx, u) } noexcept -> std::same_as<Bsdf_Interaction>;
};

template<Scattering Bsdf>
struct Material_Interaction final {
    Bsdf bsdf;
    fv4 emission;
    fv3 normal = {0.f};
    Bsdf_Flags flags{};
};

[[mttr::device]] auto emit(Spectrum_Texture emission, core::Ray_Context const& ctx, fv2 const& uv) noexcept -> fv4;
[[mttr::device]] auto perturb(Vector_Texture bump, Vector_Texture normal, core::Ray_Context const& ctx, Shape_Interaction const& intr, fv4 const& duvdxy) noexcept -> fv3;

}
