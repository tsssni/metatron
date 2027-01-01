#include <metatron/render/light/environment.hpp>
#include <metatron/core/infra/cmath.hpp>
#include <metatron/core/infra/pipeline.hpp>
#include <metatron/core/math/sphere.hpp>

namespace mttr::render {

namespace {

struct Context final {
    ft2v texture;
    f32* weights;
    uv2 size;
};

[[mttr::kernel]] auto weight(Context& ctx, uv2 px, uv2) noexcept -> void {
    if (px[0] >= ctx.size[0] || px[1] >= ctx.size[1]) return;
    auto extent = iv2{ctx.size};
    auto center = iv2{px};
    auto w = 0.f;
    for (auto dy = -2; dy <= 2; ++dy)
        for (auto dx = -2; dx <= 2; ++dx) {
            auto q = uv2{core::clamp(center + iv2{dx, dy}, iv2{0}, extent - 1)};
            auto c = ctx.texture[uv3{q, 0u}];
            w = core::max(w, core::abs(core::avg(core::shrink(c))));
        }
    ctx.weights[px[1] * ctx.size[0] + px[0]] = w;
}

auto build(ft2v texture, core::recorder& recorder) noexcept -> core::Piecewise_Distribution {
    auto size = uv2{texture.size()};
    auto weights = buf<f32>{core::prod(size)};
    auto ctx = Context{texture, weights.ptr, size};
    core::pipenc{recorder}.dispatch<weight>(ctx, size);
    auto distr = core::Piecewise_Distribution{};
    distr.update(recorder, std::move(weights), size);
    return distr;
}

}

Environment_Light::Environment_Light(Descriptor const& d, core::recorder& recorder) noexcept
: Environment_Light(
      Image_Spectrum_Texture{{d.path, Color_Space::Spectrum_Type::illuminant, d.color_space}, recorder},
      recorder
  ) {}

Environment_Light::Environment_Light(Image_Spectrum_Texture env_map, core::recorder& recorder) noexcept
: env_map(std::move(env_map)), distr(build(this->env_map.image.texture, recorder)) {}

auto Environment_Light::operator()(core::Ray const& r, fv4 const& lambda) const noexcept -> Light_Interaction {
    auto uv = core::cartesian_to_equal_area(core::normalize(r.d));
    auto half = 0.5f / fv2{distr.size};
    auto L = env_map(core::clamp(uv, half, 1.f - half), {}, lambda);
    return {
        .L = L,
        .wi = r.d,
        .p = r.o + r.d * 65504.f,
        .pdf = distr.pdf(uv) / (4.f * core::pi),
    };
}

auto Environment_Light::sample(core::Ray_Context const& ctx, fv3 const& u) const noexcept -> Light_Interaction {
    auto uv = distr.sample({u[0], u[1]});
    auto wi = core::equal_area_to_cartesian(uv);
    auto half = 0.5f / fv2{distr.size};
    return {
        .L = env_map(core::clamp(uv, half, 1.f - half), {}, ctx.lambda),
        .wi = wi,
        .p = ctx.r.o + wi * 65504.f,
        .pdf = distr.pdf(uv) / (4.f * core::pi),
    };
}

}
